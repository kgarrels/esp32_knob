#include "apps/gqrx/gqrx_client.h"

#include <Arduino.h>
#include <WiFi.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "apps/gqrx/gqrx_config.h"
#include "core/wlan.h"

namespace apps::gqrx::client {

namespace wlan = core::wlan;
namespace {

constexpr uint32_t kPollMs = 250;
constexpr uint32_t kReplyTimeoutMs = 1500;
constexpr uint32_t kConnectTimeoutMs = 3000;
constexpr uint32_t kRetryMs = 2000;
constexpr uint32_t kFreqSaveDelayMs = 5000;  // limit NVS writes while turning

TaskHandle_t task = nullptr;
SemaphoreHandle_t mutex = nullptr;
portMUX_TYPE stepLock = portMUX_INITIALIZER_UNLOCKED;
int64_t pendingHz = 0;   // queued by the UI
int64_t inflightHz = 0;  // taken by the task, not yet confirmed
int32_t snapHz = 1;      // grid of the last queued step

Status st;  // guarded by mutex
WiFiClient client;

struct Lock {
  Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex); }
};

void setLink(Link link, const char *detail = "") {
  Lock l;
  st.link = link;
  strlcpy(st.detail, detail, sizeof(st.detail));
}

// Reads one '\n'-terminated line. False on timeout or closed connection.
bool readLine(String &out, uint32_t timeoutMs) {
  out = "";
  const uint32_t t0 = millis();
  while (millis() - t0 < timeoutMs) {
    while (client.available()) {
      const int c = client.read();
      if (c == '\n') return true;
      if (c != '\r' && out.length() < 64) out += static_cast<char>(c);
    }
    if (!client.connected()) return false;
    vTaskDelay(pdMS_TO_TICKS(2));
  }
  return false;
}

// Sends one command and reads its reply: one line, or two when `lines` is 2
// and the first is not an "RPRT n" error. Returns lines read, -1 on I/O error.
int transact(const char *cmd, String out[2], int lines) {
  while (client.available()) client.read();  // drop stale replies
  if (client.print(cmd) == 0) return -1;
  if (!readLine(out[0], kReplyTimeoutMs)) return -1;
  if (lines == 1 || out[0].startsWith("RPRT")) return 1;
  if (!readLine(out[1], kReplyTimeoutMs)) return -1;
  return 2;
}

// base + delta, rounded onto the step grid towards the direction of travel.
int64_t snapped(int64_t base, int64_t delta, int32_t grid) {
  int64_t t = base + delta;
  if (grid > 1 && delta != 0) {
    const int64_t r = ((t % grid) + grid) % grid;
    if (r != 0) t = delta > 0 ? t - r : t - r + grid;
  }
  return t < 0 ? 0 : t;
}

int64_t takeHz(int32_t &grid) {
  portENTER_CRITICAL(&stepLock);
  const int64_t s = pendingHz;
  pendingHz = 0;
  inflightHz = s;
  grid = snapHz;
  portEXIT_CRITICAL(&stepLock);
  return s;
}

void finishSteps(bool ok) {
  portENTER_CRITICAL(&stepLock);
  if (!ok) pendingHz += inflightHz;  // retry after reconnect
  inflightHz = 0;
  portEXIT_CRITICAL(&stepLock);
}

void dropConnection(const char *why) {
  client.stop();
  {
    Lock l;
    st.synced = false;
  }
  setLink(Link::Failed, why);
  Serial.printf("[gqrx] %s\n", why);
}

// Asks gqrx for its frequency and mode. False on I/O error.
bool query(String r[2]) {
  if (transact("f\n", r, 1) < 0) return false;
  if (r[0].startsWith("RPRT")) {
    Lock l;
    st.synced = false;  // gqrx has not been initialised by an F command yet
  } else {
    const int64_t f = strtoll(r[0].c_str(), nullptr, 10);
    Lock l;
    st.freq = f;  // queued knob steps are applied on top of this
    st.synced = true;
  }

  const int n = transact("m\n", r, 2);
  if (n < 0) return false;
  if (n == 2) {
    Lock l;
    strlcpy(st.mode, r[0].c_str(), sizeof(st.mode));
    st.passband = r[1].toInt();
  }
  return true;
}

// Applies queued knob steps to the frequency gqrx last reported (or, while
// gqrx refuses to report one, to the stored one). False on I/O error.
bool sendSteps(String r[2]) {
  int32_t grid = 1;
  const int64_t delta = takeHz(grid);
  if (delta == 0) return true;
  int64_t base;
  {
    Lock l;
    base = st.freq;
  }
  const int64_t target = snapped(base, delta, grid);
  char cmd[40];
  snprintf(cmd, sizeof(cmd), "F %lld\n", static_cast<long long>(target));
  if (transact(cmd, r, 1) < 0) {
    finishSteps(false);
    return false;
  }
  if (r[0] == "RPRT 0") {
    Lock l;
    st.freq = target;
    st.synced = true;
  } else {
    Serial.printf("[gqrx] F %lld -> %s\n", static_cast<long long>(target), r[0].c_str());
  }
  finishSteps(true);  // a rejected frequency is not retried
  return true;
}

// One poll/step cycle on an open connection. gqrx is always asked for its
// current state before a step is sent, so the knob never overwrites a
// frequency changed in gqrx itself. False on I/O error.
bool service() {
  String r[2];
  if (!query(r)) return false;
  if (!sendSteps(r)) return false;

  if (transact("l STRENGTH\n", r, 1) < 0) return false;
  if (!r[0].startsWith("RPRT")) {
    Lock l;
    st.strength = r[0].toFloat();
    st.haveStrength = true;
  }
  return true;
}

void run(void *) {
  int64_t savedFreq = config::lastFreq();
  int64_t freqSeen = savedFreq;
  uint32_t freqChangedAt = 0;

  for (;;) {
    const config::Settings s = config::get();
    {
      Lock l;
      strlcpy(st.ip, wlan::ip().c_str(), sizeof(st.ip));
    }

    if (!wlan::configured() || !wlan::connected() || s.host.isEmpty()) {
      if (client.connected()) client.stop();
      {
        Lock l;
        st.synced = false;
      }
      setLink(!wlan::configured() ? Link::NoWlanConfig
                               : !wlan::connected() ? Link::WlanConnecting
                                                    : Link::NoHost);
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(300));
      continue;
    }

    if (!client.connected()) {
      setLink(Link::Connecting);
      Serial.printf("[gqrx] connecting to %s:%u\n", s.host.c_str(), s.port);
      if (!client.connect(s.host.c_str(), s.port, kConnectTimeoutMs)) {
        char why[96];
        snprintf(why, sizeof(why), "no answer from %s:%u", s.host.c_str(), s.port);
        dropConnection(why);
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kRetryMs));
        continue;
      }
      client.setNoDelay(true);
      // Steps turned while disconnected were relative to a frequency gqrx
      // may no longer have: drop them and start from what gqrx reports.
      portENTER_CRITICAL(&stepLock);
      pendingHz = 0;
      portEXIT_CRITICAL(&stepLock);
      {
        // Until gqrx reports a frequency, steps start from the stored one.
        Lock l;
        st.freq = config::lastFreq();
        st.synced = false;
        st.mode[0] = '\0';
        st.passband = 0;
      }
      setLink(Link::Connected);
    }

    if (!service()) {
      // gqrx accepts the TCP connection and closes it at once when our
      // address is not in its allowed hosts list.
      dropConnection("gqrx closed the connection");
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kRetryMs));
      continue;
    }

    // Remember the frequency for the next power-up, without wearing the flash.
    int64_t f;
    bool synced;
    {
      Lock l;
      f = st.freq;
      synced = st.synced;
    }
    if (synced && f != freqSeen) {
      freqSeen = f;
      freqChangedAt = millis();
    }
    if (freqSeen != savedFreq && millis() - freqChangedAt > kFreqSaveDelayMs) {
      config::setLastFreq(freqSeen);
      savedFreq = freqSeen;
    }

    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kPollMs));
  }
}

}  // namespace

void begin() {
  mutex = xSemaphoreCreateMutex();
  st.freq = config::lastFreq();
  // Core 0: the Arduino loop (LVGL) runs on core 1.
  xTaskCreatePinnedToCore(run, "gqrx", 6144, nullptr, 2, &task, 0);
}

void addSteps(int32_t steps, int32_t stepHz) {
  if (steps == 0 || stepHz <= 0) return;
  portENTER_CRITICAL(&stepLock);
  // Snap to the finest step queued in this batch.
  snapHz = (pendingHz == 0 || stepHz < snapHz) ? stepHz : snapHz;
  pendingHz += static_cast<int64_t>(steps) * stepHz;
  portEXIT_CRITICAL(&stepLock);
  if (task) xTaskNotifyGive(task);
}

Status status() {
  Status s;
  {
    Lock l;
    s = st;
  }
  portENTER_CRITICAL(&stepLock);
  const int64_t queued = pendingHz + inflightHz;
  const int32_t grid = snapHz;
  portEXIT_CRITICAL(&stepLock);
  s.displayFreq = snapped(s.freq, queued, grid);
  return s;
}

}  // namespace apps::gqrx::client

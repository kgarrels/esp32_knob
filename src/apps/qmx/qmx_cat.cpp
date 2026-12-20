#include "apps/qmx/qmx_cat.h"

#include <Arduino.h>
#include <freertos/FreeRTOS.h>

#include <atomic>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>

#include "apps/qmx/usb_cdc_host.h"

namespace apps::qmx::cat {
namespace {

constexpr uint32_t kPollMs = 150;         // IF; poll period
constexpr uint32_t kReplyTimeoutMs = 500; // an IF; reply must arrive within this
constexpr uint32_t kStaleMs = 2000;       // no valid reply for this long: not synced
constexpr size_t kMaxMsg = 64;

TaskHandle_t task = nullptr;
SemaphoreHandle_t mutex = nullptr;
portMUX_TYPE stepLock = portMUX_INITIALIZER_UNLOCKED;

Status st;  // guarded by mutex
int64_t pendingHz = 0;
int64_t inflightHz = 0;
int32_t snapHz = 1;

// Reply bookkeeping (task only).
char msg[kMaxMsg + 1];
size_t msgLen = 0;
bool ifOutstanding = false;
uint32_t ifSentAt = 0;
uint32_t lastPoll = 0;
uint32_t lastGoodReply = 0;
int discardIf = 0;  // IF replies that predate our last FA command
std::atomic<int> pendingBand{0};

struct Lock {
  Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex); }
};

int64_t snapped(int64_t base, int64_t delta, int32_t grid) {
  int64_t t = base + delta;
  if (grid > 1 && delta != 0) {
    const int64_t r = ((t % grid) + grid) % grid;
    if (r != 0) t = delta > 0 ? t - r : t - r + grid;
  }
  return t < 0 ? 0 : t;
}

const char *modeName(char c) {
  switch (c) {
    case '1': return "LSB";
    case '2': return "USB";
    case '3': return "CW";
    case '4': return "FM";
    case '5': return "AM";
    case '6': return "DIGI";
    case '7': return "CW-R";
    case '8': return "SWR";
    case '9': return "DIGI-R";
    default: return "?";
  }
}

void send(const char *cmd) { usbcdc::write(reinterpret_cast<const uint8_t *>(cmd), strlen(cmd)); }

// IF reply body (after "IF"): [0..10] freq, [11..15] spaces, [16..20] RIT,
// [21] RIT on, [22] XIT, [23] bank, [24..25] channel, [26] TX, [27] mode, ...
void handleIf(const char *body, size_t len) {
  ifOutstanding = false;
  if (discardIf > 0) {
    --discardIf;
    return;
  }
  if (len < 28) return;
  char digits[12];
  memcpy(digits, body, 11);
  digits[11] = '\0';
  const int64_t f = strtoll(digits, nullptr, 10);
  lastGoodReply = millis();
  Lock l;
  portENTER_CRITICAL(&stepLock);
  const bool idle = pendingHz == 0 && inflightHz == 0;
  portEXIT_CRITICAL(&stepLock);
  if (idle && f > 0) st.freq = f;
  st.tx = body[26] == '1';
  strlcpy(st.mode, modeName(body[27]), sizeof(st.mode));
  st.synced = true;
}

void handleMessage() {
  msg[msgLen] = '\0';
  if (msgLen >= 2 && msg[0] == 'I' && msg[1] == 'F') {
    handleIf(msg + 2, msgLen - 2);
  } else if (msgLen >= 3 && msg[0] == 'S' && msg[1] == 'M') {
    // "SM<digits>;" (some Kenwood dialects put a 0 channel digit first;
    // all digits together are still the value then, as it is < 1000).
    Lock l;
    st.smeterDb = atoi(msg + 2);
  } else if (msgLen >= 1 && msg[0] == '?') {
    ifOutstanding = false;  // error reply; try again with the next poll
  }
  msgLen = 0;
}

void readReplies() {
  uint8_t buf[64];
  size_t n;
  while ((n = usbcdc::read(buf, sizeof(buf))) > 0) {
    for (size_t i = 0; i < n; ++i) {
      const char c = static_cast<char>(buf[i]);
      if (c == ';') {
        handleMessage();
      } else if (c != '\r' && c != '\n') {
        if (msgLen < kMaxMsg) msg[msgLen++] = c;
      }
    }
  }
}

void sendSteps() {
  int32_t grid;
  int64_t delta;
  portENTER_CRITICAL(&stepLock);
  delta = pendingHz;
  pendingHz = 0;
  inflightHz = delta;
  grid = snapHz;
  portEXIT_CRITICAL(&stepLock);
  if (delta == 0) return;

  int64_t base;
  bool synced;
  {
    Lock l;
    base = st.freq;
    synced = st.synced;
  }
  if (synced) {
    const int64_t target = snapped(base, delta, grid);
    char cmd[24];
    snprintf(cmd, sizeof(cmd), "FA%011lld;", static_cast<long long>(target));
    send(cmd);
    if (ifOutstanding) discardIf = 1;  // that reply still has the old frequency
    Lock l;
    st.freq = target;
  }
  // Without a known frequency there is nothing to step from: drop the turn.
  portENTER_CRITICAL(&stepLock);
  inflightHz = 0;
  portEXIT_CRITICAL(&stepLock);
}

void run(void *) {
  bool wasMounted = false;

  for (;;) {
    const usbcdc::Info u = usbcdc::info();
    const bool mounted = u.open;
    if (mounted != wasMounted) {
      wasMounted = mounted;
      msgLen = 0;
      ifOutstanding = false;
      discardIf = 0;
      Lock l;
      st.link = mounted ? Link::Connected : Link::NoDevice;
      st.synced = false;
      st.tx = false;
      st.mode[0] = '\0';
    }
    if (!mounted) {
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }

    readReplies();
    if (const int b = pendingBand.exchange(0)) {
      // Drop queued knob steps: they were relative to the old band.
      portENTER_CRITICAL(&stepLock);
      pendingHz = 0;
      portEXIT_CRITICAL(&stepLock);
      for (int i = 0; i < (b > 0 ? b : -b); ++i) send(b > 0 ? "BU;" : "BD;");
      if (ifOutstanding) discardIf = 1;
    }
    sendSteps();

    const uint32_t now = millis();
    if (ifOutstanding && now - ifSentAt > kReplyTimeoutMs) {
      ifOutstanding = false;
      discardIf = 0;
    }
    if (!ifOutstanding && now - lastPoll >= kPollMs) {
      send("IF;SM;");
      ifOutstanding = true;
      ifSentAt = lastPoll = now;
    }
    if (now - lastGoodReply > kStaleMs) {
      Lock l;
      st.synced = false;
    }
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
  }
}

}  // namespace

void begin() {
  if (task) return;
  mutex = xSemaphoreCreateMutex();
  st.link = Link::NoDevice;
  xTaskCreatePinnedToCore(run, "qmx", 6144, nullptr, 2, &task, 0);
}

// USB host start/stop can take a few hundred ms: run it off the UI thread,
// in order, on a small worker task.
QueueHandle_t activeQueue = nullptr;

void activeTask(void *) {
  for (;;) {
    bool on;
    xQueueReceive(activeQueue, &on, portMAX_DELAY);
    bool next;
    while (xQueueReceive(activeQueue, &next, 0) == pdTRUE) on = next;  // keep the latest
    if (on) usbcdc::begin();
    else usbcdc::end();
  }
}

void setActive(bool on) {
  if (!activeQueue) {
    activeQueue = xQueueCreate(4, sizeof(bool));
    xTaskCreatePinnedToCore(activeTask, "qmxusb", 4096, nullptr, 3, nullptr, 0);
  }
  xQueueSend(activeQueue, &on, 0);
}

void bandStep(int dir) {
  pendingBand += dir;
  if (task) xTaskNotifyGive(task);
}

void addSteps(int32_t steps, int32_t stepHz) {
  if (steps == 0 || stepHz <= 0) return;
  portENTER_CRITICAL(&stepLock);
  snapHz = (pendingHz == 0 || stepHz < snapHz) ? stepHz : snapHz;
  pendingHz += static_cast<int64_t>(steps) * stepHz;
  portEXIT_CRITICAL(&stepLock);
  if (task) xTaskNotifyGive(task);
}

Status status() {
  Status s;
  if (!mutex) return s;
  {
    Lock l;
    s = st;
  }
  portENTER_CRITICAL(&stepLock);
  const int64_t queued = pendingHz + inflightHz;
  const int32_t grid = snapHz;
  portEXIT_CRITICAL(&stepLock);
  s.displayFreq = s.synced ? snapped(s.freq, queued, grid) : s.freq;
  return s;
}

}  // namespace apps::qmx::cat

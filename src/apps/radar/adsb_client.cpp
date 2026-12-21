#include "apps/radar/adsb_client.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#include <algorithm>
#include <cmath>

#include "core/wlan.h"

namespace apps::radar::adsb {
namespace {

// adsb.lol takes the radius in nautical miles.
const int kQueryNm = static_cast<int>(std::ceil(kMaxRangeKm / 1.852));
constexpr uint32_t kMinSpacingMs = 5000;  // never faster than this (burst limit)

TaskHandle_t task = nullptr;
SemaphoreHandle_t lock = nullptr;
volatile bool active = false;
uint32_t lastFetchMs = 0;
bool fetchedOnce = false;

Snapshot shared;   // guarded by lock
Snapshot scratch;  // the task's work copy

void setState(State s, const char *detail = "") {
  xSemaphoreTake(lock, portMAX_DELAY);
  shared.state = s;
  strlcpy(shared.detail, detail, sizeof(shared.detail));
  xSemaphoreGive(lock);
}

bool fetch() {
  char url[96];
  snprintf(url, sizeof(url), "https://api.adsb.lol/v2/point/%.6f/%.6f/%d", kCenterLat, kCenterLon, kQueryNm);

  // Public, read-only data: no certificate check, so no CA bundle to maintain.
  WiFiClientSecure tls;
  tls.setInsecure();
  HTTPClient http;
  http.setTimeout(10000);
  http.setUserAgent("esp32-knob-radar/1.0");
  if (!http.begin(tls, url)) {
    setState(State::Error, "bad URL");
    return false;
  }
  const int code = http.GET();
  if (code != HTTP_CODE_OK) {
    char msg[48];
    if (code == 429) snprintf(msg, sizeof(msg), "adsb.lol: rate limited");
    else if (code < 0) snprintf(msg, sizeof(msg), "%s", HTTPClient::errorToString(code).c_str());
    else snprintf(msg, sizeof(msg), "adsb.lol: HTTP %d", code);
    http.end();
    setState(State::Error, msg);
    return false;
  }
  const String body = http.getString();  // handles chunked transfer
  http.end();
  const uint32_t now = millis();

  JsonDocument filter;
  for (const char *k : {"hex", "flight", "r", "lat", "lon", "seen_pos", "track", "true_heading", "gs",
                        "alt_baro", "baro_rate", "geom_rate", "squawk", "dst", "t", "nav_altitude_mcp", "dbFlags"})
    filter["ac"][0][k] = true;
  JsonDocument doc;
  const DeserializationError err = deserializeJson(doc, body, DeserializationOption::Filter(filter));
  if (err) {
    char msg[48];
    snprintf(msg, sizeof(msg), "JSON: %s", err.c_str());
    setState(State::Error, msg);
    return false;
  }

  // Keep the closest kMaxPlanes.
  JsonArray ac = doc["ac"].as<JsonArray>();
  struct Ref { float dst; JsonObject o; };
  static Ref refs[512];
  int n = 0;
  for (JsonObject a : ac) {
    if (n >= 512) break;
    if (a["lat"].isNull() || a["lon"].isNull()) continue;
    refs[n++] = {a["dst"] | 999.0f, a};
  }
  const int keep = std::min(n, kMaxPlanes);
  std::partial_sort(refs, refs + keep, refs + n, [](const Ref &x, const Ref &y) { return x.dst < y.dst; });

  for (int i = 0; i < keep; ++i) {
    JsonObject a = refs[i].o;
    Plane &p = scratch.planes[i];
    strlcpy(p.hex, a["hex"] | "", sizeof(p.hex));
    // Callsign: flight (space padded), else registration, else hex.
    char cs[16];
    strlcpy(cs, a["flight"] | "", sizeof(cs));
    for (int j = strlen(cs) - 1; j >= 0 && cs[j] == ' '; --j) cs[j] = '\0';
    if (!cs[0]) strlcpy(cs, a["r"] | "", sizeof(cs));
    if (!cs[0]) {
      strlcpy(cs, p.hex, sizeof(cs));
      for (char *c = cs; *c; ++c) *c = toupper(*c);
    }
    strlcpy(p.callsign, cs, sizeof(p.callsign));
    strlcpy(p.reg, a["r"] | "", sizeof(p.reg));
    strlcpy(p.type, a["t"] | "", sizeof(p.type));
    p.selAlt = a["nav_altitude_mcp"] | 0;
    p.military = (a["dbFlags"] | 0) & 1;
    p.lat = a["lat"];
    p.lon = a["lon"];
    p.posMs = now - static_cast<uint32_t>((a["seen_pos"] | 0.0f) * 1000);
    p.track = a["track"].is<float>() ? a["track"].as<float>()
              : a["true_heading"].is<float>() ? a["true_heading"].as<float>() : NAN;
    p.gs = a["gs"].is<float>() ? a["gs"].as<float>() : NAN;
    JsonVariant alt = a["alt_baro"];
    p.ground = alt.is<const char *>();  // "ground"
    p.hasAlt = alt.is<int>();
    p.alt = p.hasAlt ? alt.as<int>() : 0;
    p.vs = a["baro_rate"].is<int>() ? a["baro_rate"].as<int>() : (a["geom_rate"] | 0);
    const char *sq = a["squawk"] | "";
    strlcpy(p.squawk, sq, sizeof(p.squawk));
    p.emergency = !strcmp(sq, "7500") || !strcmp(sq, "7600") || !strcmp(sq, "7700");
  }

  xSemaphoreTake(lock, portMAX_DELAY);
  memcpy(shared.planes, scratch.planes, sizeof(Plane) * keep);
  shared.count = keep;
  shared.fetchedMs = now;
  shared.seq++;
  shared.state = State::Ok;
  shared.detail[0] = '\0';
  xSemaphoreGive(lock);
  return true;
}

void run(void *) {
  for (;;) {
    if (!active) {
      ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
      continue;
    }
    if (!core::wlan::connected()) {
      setState(State::NoWlan);
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(1000));
      continue;
    }
    // Due? (also enforces the minimum spacing after a page flip)
    const uint32_t since = millis() - lastFetchMs;
    if (fetchedOnce && since < kIntervalMs) {
      ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(kIntervalMs - since));
      continue;
    }
    if (!fetchedOnce) setState(State::Loading);
    lastFetchMs = millis();
    fetchedOnce = true;
    fetch();
    vTaskDelay(pdMS_TO_TICKS(kMinSpacingMs));
  }
}

}  // namespace

void begin() {
  if (task) return;
  lock = xSemaphoreCreateMutex();
  // TLS needs a big stack.
  xTaskCreatePinnedToCore(run, "adsb", 12288, nullptr, 1, &task, 0);
}

void setActive(bool a) {
  active = a;
  if (a && task) xTaskNotifyGive(task);
}

bool snapshot(Snapshot &out, uint32_t haveSeq) {
  xSemaphoreTake(lock, portMAX_DELAY);
  const bool fresh = shared.seq != haveSeq;
  out.state = shared.state;
  strlcpy(out.detail, shared.detail, sizeof(out.detail));
  if (fresh) {
    memcpy(out.planes, shared.planes, sizeof(Plane) * shared.count);
    out.count = shared.count;
    out.fetchedMs = shared.fetchedMs;
    out.seq = shared.seq;
  }
  xSemaphoreGive(lock);
  return fresh;
}

}  // namespace apps::radar::adsb

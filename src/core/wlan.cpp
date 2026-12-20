#include "core/wlan.h"

#include <WiFi.h>

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "include/secrets.h is missing: copy include/secrets.example.h and fill in your values"
#endif

namespace core::wlan {

void begin() {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname("gqrx-knob");
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);  // lower latency for the remote control link

  if (!configured()) {
    Serial.println("[wlan] no SSID in secrets.h");
    return;
  }
  Serial.printf("[wlan] connecting to '%s'\n", SECRET_WLAN_SSID);
  WiFi.begin(SECRET_WLAN_SSID, SECRET_WLAN_PASSWORD);
}

bool configured() { return SECRET_WLAN_SSID[0] != '\0'; }

const char *ssid() { return SECRET_WLAN_SSID; }

bool connected() { return WiFi.status() == WL_CONNECTED; }

String ip() { return connected() ? WiFi.localIP().toString() : String(); }

}  // namespace core::wlan

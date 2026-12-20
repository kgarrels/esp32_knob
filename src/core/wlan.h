#pragma once

#include <Arduino.h>

// WLAN station shared by all apps. Credentials come from include/secrets.h.
namespace core::wlan {

// Starts station mode and connects. Reconnects automatically.
void begin();

bool configured();
const char *ssid();

bool connected();
String ip();

}  // namespace core::wlan

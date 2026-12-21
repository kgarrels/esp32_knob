// Multi-app firmware for the Waveshare ESP32-S3-Knob-Touch-LCD-1.8
// (ESP32-S3 side). Apps live in src/apps/<name>/, the launcher in src/core/.

#include <Arduino.h>
#include <Wire.h>

#include "apps/gqrx/gqrx_app.h"
#include "apps/hello/hello_app.h"
#include "apps/pomodoro/pomodoro_app.h"
#include "apps/qmx/qmx_app.h"
#include "apps/radar/radar_app.h"
#include "board_pins.h"
#include "hal/display.h"
#include "hal/haptics.h"
#include "hal/input.h"
#include "hal/knob.h"
#include "core/launcher.h"
#include "core/wlan.h"
#include "hal/touch.h"

// Apps in page order: swipe up for the next one, down for the previous one.
static const core::App *const kApps[] = {
    &apps::gqrx::app,
    &apps::radar::app,
    &apps::pomodoro::app,
    &apps::hello::app,
    // Last on purpose: showing it starts USB host mode (see qmx_app.h).
    &apps::qmx::app,
};

void setup() {
  Serial.begin(115200);
  delay(200);
  Serial.printf("\n[boot] ESP32-S3 Knob | PSRAM %u KB free | flash %u MB\n",
                ESP.getFreePsram() / 1024, ESP.getFlashChipSize() / (1024 * 1024));

  core::wlan::begin();

  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, I2C_FREQ_HZ);

  if (!display::begin()) {
    Serial.println("[boot] display failed, halting");
    while (true) delay(1000);
  }
  touch::begin();
  haptics::begin();
  knob::begin();

  input::begin();
  core::launcher::begin(kApps, sizeof(kApps) / sizeof(kApps[0]));

  Serial.println("[boot] ready");
}

void loop() {
  display::loop();
  delay(5);
}

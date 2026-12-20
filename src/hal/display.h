#pragma once

#include <stdint.h>

// ST77916 panel + LVGL display driver.
namespace display {

// Initialises the panel, backlight and LVGL. Call once, before any UI code.
bool begin();

// 0 = off, 255 = full brightness (LEDC PWM).
void setBrightness(uint8_t level);

// Runs LVGL timers. Call from loop().
void loop();

}  // namespace display

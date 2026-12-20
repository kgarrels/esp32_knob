#pragma once

#include <stdint.h>

#include <initializer_list>

// DRV2605 haptic driver on the shared I2C bus (Wire).
namespace haptics {

// Common effects from the DRV2605 ROM library.
enum Effect : uint8_t {
  kStrongClick = 1,
  kSharpClick = 4,
  kSoftBump = 7,
  kDoubleClick = 10,
  kStrongBuzz = 14,
  kTick = 24,
};

// Enables the driver and selects internal-trigger mode. Wire must be started.
bool begin();

// Fires one ROM effect (non-blocking).
void play(uint8_t effect);

// Plays up to 7 effects back to back, with a 100 ms gap between them.
void playSequence(std::initializer_list<uint8_t> effects);

// Drives the motor continuously at full strength until switched off
// (alarms). Keep the on-time short, e.g. bursts of a few hundred ms.
void setContinuous(bool on);

}  // namespace haptics

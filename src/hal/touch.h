#pragma once

#include <stdint.h>

// CST816D capacitive touch controller on the shared I2C bus (Wire).
namespace touch {

// Resets the controller. Wire must already be started.
bool begin();

// Returns true while a finger is down; x/y are in display coordinates.
bool read(int16_t &x, int16_t &y);

}  // namespace touch

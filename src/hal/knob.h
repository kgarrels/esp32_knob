#pragma once

#include <stdint.h>

// Rotary knob on the ESP32-S3 side.
//
// The knob is not quadrature: each detent pulls either the CW or the CCW line
// low for a few ms. The lines are sampled every 1 ms from an esp_timer and
// debounced, because edge interrupts ring and miss detents on fast spins.
namespace knob {

void begin();

// Detents since the last call: positive = clockwise.
int32_t takeDelta();

// As takeDelta(), split by turning speed: a detent that follows the previous
// one within kFastIntervalMs counts as fast.
constexpr uint32_t kFastIntervalMs = 70;
void takeDelta(int32_t &slow, int32_t &fast);

}  // namespace knob

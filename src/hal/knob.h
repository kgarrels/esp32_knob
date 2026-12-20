#pragma once

#include <stdint.h>

// Rotary knob on the ESP32-S3 side.
//
// The knob is not quadrature: each detent pulls either the CW or the CCW line
// low for a few ms. The lines are sampled every 0.5 ms from a hardware timer
// interrupt and debounced, because edge interrupts ring and miss detents on
// fast spins.
namespace knob {

void begin();

// Detents since the last call: positive = clockwise.
int32_t takeDelta();

// As takeDelta(), split by turning speed: a detent that follows the previous
// one within kFastIntervalMs counts as fast. After a fast detent, the next
// ones in the same direction stay fast while they come within kFastHoldMs.
constexpr uint32_t kFastIntervalMs = 70;
constexpr uint32_t kFastHoldMs = 200;
void takeDelta(int32_t &slow, int32_t &fast);

}  // namespace knob

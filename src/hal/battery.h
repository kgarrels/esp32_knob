#pragma once

#include <stdint.h>

// LiPo voltage via the board's battery divider (PIN_BAT_ADC, unverified
// pin/ratio: see board_pins.h). Averaged; call sample() periodically.
namespace battery {

void begin();
void sample();             // take one reading into the running average
uint32_t adcMilliVolts();  // averaged voltage at the ADC pin
uint32_t milliVolts();     // estimated battery voltage
int percent();             // 0..100 from a typical LiPo discharge curve

}  // namespace battery

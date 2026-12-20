#include "hal/battery.h"

#include <Arduino.h>

#include "board_pins.h"

namespace battery {
namespace {

float avgMv = 0;  // ADC pin, exponential moving average

}  // namespace

void begin() {
  analogSetPinAttenuation(PIN_BAT_ADC, ADC_11db);
  avgMv = analogReadMilliVolts(PIN_BAT_ADC);
}

void sample() {
  const float mv = analogReadMilliVolts(PIN_BAT_ADC);
  avgMv = avgMv == 0 ? mv : avgMv * 0.9f + mv * 0.1f;
}

uint32_t adcMilliVolts() { return static_cast<uint32_t>(avgMv + 0.5f); }

uint32_t milliVolts() { return static_cast<uint32_t>(avgMv * BAT_DIVIDER_RATIO + 0.5f); }

int percent() {
  // Resting LiPo voltage -> charge, linear between points.
  static const uint16_t mv[] = {3300, 3500, 3600, 3700, 3750, 3800, 3850, 3950, 4050, 4200};
  static const uint8_t pc[] = {0, 5, 10, 20, 30, 40, 50, 65, 80, 100};
  const uint32_t v = milliVolts();
  if (v <= mv[0]) return 0;
  for (int i = 1; i < 10; ++i)
    if (v <= mv[i]) return pc[i - 1] + (pc[i] - pc[i - 1]) * (int)(v - mv[i - 1]) / (mv[i] - mv[i - 1]);
  return 100;
}

}  // namespace battery

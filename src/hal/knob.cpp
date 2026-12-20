#include "knob.h"

#include <Arduino.h>
#include <esp_timer.h>

#include "board_pins.h"

namespace knob {
namespace {

constexpr uint64_t kSamplePeriodUs = 1000;
constexpr uint8_t kStableSamples = 2;

// bit1 = CW line, bit0 = CCW line; 1 = high (idle).
constexpr uint8_t kIdle = 0b11;
constexpr uint8_t kCw = 0b01;
constexpr uint8_t kCcw = 0b10;

esp_timer_handle_t timer = nullptr;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
int32_t pendingSlow = 0;
int32_t pendingFast = 0;
int64_t lastDetentUs = 0;

uint8_t candidate = kIdle;
uint8_t stableCount = 0;
bool armed = true;  // re-armed once both lines are back to idle

void sample(void *) {
  const uint8_t now = (digitalRead(PIN_KNOB_CW) ? 0b10 : 0) | (digitalRead(PIN_KNOB_CCW) ? 0b01 : 0);

  if (now != candidate) {
    candidate = now;
    stableCount = 1;
    return;
  }
  if (stableCount >= kStableSamples) return;  // already handled this level
  if (++stableCount < kStableSamples) return;

  // `candidate` just became the debounced state.
  if (candidate == kIdle) {
    armed = true;
    return;
  }
  if (!armed || (candidate != kCw && candidate != kCcw)) return;

  armed = false;
  const int8_t dir = (candidate == kCw) ? 1 : -1;
  // Pulse starts are about 15-50 ms apart on a quick spin and several
  // hundred ms apart for single clicks (measured on this board).
  const int64_t tUs = esp_timer_get_time();
  const bool fast = tUs - lastDetentUs < static_cast<int64_t>(kFastIntervalMs) * 1000;
  lastDetentUs = tUs;
  portENTER_CRITICAL(&lock);
  (fast ? pendingFast : pendingSlow) += dir;
  portEXIT_CRITICAL(&lock);
}

}  // namespace

void begin() {
  pinMode(PIN_KNOB_CW, INPUT_PULLUP);
  pinMode(PIN_KNOB_CCW, INPUT_PULLUP);

  const esp_timer_create_args_t args = {
      .callback = &sample,
      .arg = nullptr,
      .dispatch_method = ESP_TIMER_TASK,
      .name = "knob",
      .skip_unhandled_events = true,
  };
  ESP_ERROR_CHECK(esp_timer_create(&args, &timer));
  ESP_ERROR_CHECK(esp_timer_start_periodic(timer, kSamplePeriodUs));
}

void takeDelta(int32_t &slow, int32_t &fast) {
  portENTER_CRITICAL(&lock);
  slow = pendingSlow;
  fast = pendingFast;
  pendingSlow = pendingFast = 0;
  portEXIT_CRITICAL(&lock);
}

int32_t takeDelta() {
  int32_t slow, fast;
  takeDelta(slow, fast);
  return slow + fast;
}

}  // namespace knob

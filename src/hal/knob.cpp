#include "knob.h"

#include <Arduino.h>
#include <driver/gptimer.h>
#include <esp_attr.h>
#include <esp_timer.h>
#include <soc/gpio_reg.h>

#include "board_pins.h"

namespace knob {
namespace {

// 0.5 ms x 2 stable samples: pulses of 1 ms and longer count. The shortest
// pulses on fast spins are around 1-2 ms.
constexpr uint64_t kSamplePeriodUs = 500;
constexpr uint8_t kStableSamples = 2;

// bit1 = CW line, bit0 = CCW line; 1 = high (idle).
constexpr uint8_t kIdle = 0b11;
constexpr uint8_t kCw = 0b01;
constexpr uint8_t kCcw = 0b10;

gptimer_handle_t timer = nullptr;
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
int32_t pendingSlow = 0;
int32_t pendingFast = 0;
int64_t lastDetentUs = 0;
bool lastFast = false;  // previous detent counted as fast
int8_t lastDir = 0;

uint8_t candidate = kIdle;
uint8_t stableCount = 0;
bool armed = true;  // re-armed once both lines are back to idle

// Runs in a hardware timer interrupt, not a task: on CPU 0 the esp_timer task
// shares the core with the higher-priority WLAN task, and a few ms without
// sampling swallow a whole detent pulse on a fast spin.
bool IRAM_ATTR sample(gptimer_handle_t, const gptimer_alarm_event_data_t *, void *) {
  const uint32_t in = REG_READ(GPIO_IN_REG);  // GPIO 0..31, IRAM-safe
  const uint8_t now = ((in >> PIN_KNOB_CW) & 1 ? 0b10 : 0) | ((in >> PIN_KNOB_CCW) & 1 ? 0b01 : 0);

  if (now != candidate) {
    candidate = now;
    stableCount = 1;
    return false;
  }
  if (stableCount >= kStableSamples) return false;  // already handled this level
  if (++stableCount < kStableSamples) return false;

  // `candidate` just became the debounced state.
  if (candidate == kIdle) {
    armed = true;
    return false;
  }
  if (!armed || (candidate != kCw && candidate != kCcw)) return false;

  armed = false;
  const int8_t dir = (candidate == kCw) ? 1 : -1;
  // Pulse starts are about 15-50 ms apart on a quick spin and several
  // hundred ms apart for single clicks (measured on this board).
  // A spin speeds up and slows down: once fast, stay fast until a pause or
  // a change of direction, so the slower stretches of one spin don't drop
  // to the fine step.
  const int64_t tUs = esp_timer_get_time();
  const int64_t dtUs = tUs - lastDetentUs;
  const bool fast = dtUs < static_cast<int64_t>(kFastIntervalMs) * 1000 ||
                    (lastFast && dir == lastDir && dtUs < static_cast<int64_t>(kFastHoldMs) * 1000);
  lastDetentUs = tUs;
  lastFast = fast;
  lastDir = dir;
  portENTER_CRITICAL_ISR(&lock);
  (fast ? pendingFast : pendingSlow) += dir;
  portEXIT_CRITICAL_ISR(&lock);
  return false;
}

}  // namespace

void begin() {
  pinMode(PIN_KNOB_CW, INPUT_PULLUP);
  pinMode(PIN_KNOB_CCW, INPUT_PULLUP);

  // 1 MHz timer, alarm every kSamplePeriodUs. The interrupt is allocated on
  // the calling core (setup() runs on CPU 1, away from the WLAN stack).
  const gptimer_config_t cfg = {
      .clk_src = GPTIMER_CLK_SRC_DEFAULT,
      .direction = GPTIMER_COUNT_UP,
      .resolution_hz = 1000000,
  };
  ESP_ERROR_CHECK(gptimer_new_timer(&cfg, &timer));
  const gptimer_event_callbacks_t cbs = {.on_alarm = sample};
  ESP_ERROR_CHECK(gptimer_register_event_callbacks(timer, &cbs, nullptr));
  gptimer_alarm_config_t alarm = {};
  alarm.alarm_count = kSamplePeriodUs;
  alarm.reload_count = 0;
  alarm.flags.auto_reload_on_alarm = true;
  ESP_ERROR_CHECK(gptimer_set_alarm_action(timer, &alarm));
  ESP_ERROR_CHECK(gptimer_enable(timer));
  ESP_ERROR_CHECK(gptimer_start(timer));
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

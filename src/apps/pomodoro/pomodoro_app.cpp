#include "apps/pomodoro/pomodoro_app.h"

#include <Arduino.h>
#include <Preferences.h>

#include "hal/display.h"
#include "hal/haptics.h"

namespace apps::pomodoro {
namespace {

constexpr int kDefaultFocusMin = 25;
constexpr int kDefaultBreakMin = 5;
constexpr int kMinMinutes = 1;
constexpr int kMaxMinutes = 120;
constexpr int kFastStepMin = 5;

constexpr uint32_t kTimerMs = 50;           // background timer period
constexpr uint32_t kAlarmPeriodMs = 1200;   // pattern: on 400, off 200, on 400, off 200
constexpr uint32_t kAlarmTimeoutMs = 5000;  // stop buzzing/flashing after 5 s
constexpr uint8_t kBrightnessNormal = 200;  // as set by display::begin()

enum Phase : uint8_t { kFocus, kBreak };
enum State : uint8_t { kIdle, kRunning, kPaused, kAlarm };

Preferences prefs;
int minutes[2] = {kDefaultFocusMin, kDefaultBreakMin};
Phase phase = kFocus;
State state = kIdle;
Phase editing = kFocus;    // which length the knob changes while stopped
uint32_t remainingMs = 0;  // valid when not running
uint32_t endAt = 0;        // millis() at phase end, while running
uint32_t alarmStart = 0;
bool alarmOn = false;  // current on/off half of the alarm pattern
int focusDone = 0;  // completed focus phases

lv_obj_t *ring = nullptr;
lv_obj_t *phaseLabel = nullptr;
lv_obj_t *timeLabel = nullptr;
lv_obj_t *hintLabel = nullptr;
lv_obj_t *countLabel = nullptr;
lv_obj_t *lenLabels[2] = {};
lv_obj_t *flash = nullptr;  // full-screen alarm overlay on the top layer
lv_obj_t *flashLabel = nullptr;

lv_color_t phaseColor(Phase p) {
  return lv_palette_main(p == kFocus ? LV_PALETTE_RED : LV_PALETTE_GREEN);
}

uint32_t phaseMs(Phase p) { return static_cast<uint32_t>(minutes[p]) * 60000UL; }

uint32_t remaining() {
  if (state != kRunning) return remainingMs;
  const int32_t left = static_cast<int32_t>(endAt - millis());
  return left > 0 ? static_cast<uint32_t>(left) : 0;
}

void render() {
  const uint32_t left = remaining();
  const uint32_t secs = (left + 999) / 1000;  // round up: show 25:00 at start
  lv_label_set_text_fmt(timeLabel, "%02lu:%02lu", static_cast<unsigned long>(secs / 60),
                        static_cast<unsigned long>(secs % 60));

  lv_label_set_text(phaseLabel, phase == kFocus ? "FOCUS" : "BREAK");
  lv_obj_set_style_text_color(phaseLabel, phaseColor(phase), 0);

  const uint32_t total = phaseMs(phase);
  lv_arc_set_value(ring, total ? static_cast<int16_t>((uint64_t)left * 1000 / total) : 0);
  lv_obj_set_style_arc_color(ring, phaseColor(phase), LV_PART_INDICATOR);

  switch (state) {
    case kIdle: lv_label_set_text(hintLabel, "tap to start"); break;
    case kRunning: lv_label_set_text(hintLabel, "tap to pause"); break;
    case kPaused: lv_label_set_text(hintLabel, "paused - hold to reset"); break;
    case kAlarm:
      lv_label_set_text(hintLabel, phase == kFocus ? "focus done - tap for break"
                                                   : "break over - tap to focus");
      break;
  }
  lv_obj_set_style_text_color(timeLabel,
                              state == kAlarm ? phaseColor(phase)
                              : state == kRunning ? lv_color_white()
                                                  : lv_palette_main(LV_PALETTE_GREY),
                              0);

  lv_label_set_text_fmt(countLabel, "done: %d", focusDone);

  const bool stopped = state == kIdle || state == kPaused;
  for (int p = 0; p < 2; ++p) {
    lv_label_set_text_fmt(lenLabels[p], "%s %d", p == kFocus ? "Focus" : "Break", minutes[p]);
    const bool sel = stopped && editing == p;
    lv_obj_set_style_border_width(lenLabels[p], sel ? 2 : 0, 0);
    lv_obj_set_style_text_color(lenLabels[p], sel ? lv_color_white()
                                                  : lv_palette_main(LV_PALETTE_GREY), 0);
  }
}

void setAlarmOutput(bool on) {
  if (on == alarmOn) return;
  alarmOn = on;
  haptics::setContinuous(on);
  lv_obj_set_style_bg_opa(flash, on ? LV_OPA_COVER : LV_OPA_20, 0);
  display::setBrightness(on ? 255 : kBrightnessNormal);
}

void stopAlarm() {
  setAlarmOutput(false);
  lv_obj_add_flag(flash, LV_OBJ_FLAG_HIDDEN);
}

void startPhase(Phase p) {
  phase = p;
  endAt = millis() + phaseMs(p);
  state = kRunning;
}

void toIdle(Phase p) {
  phase = p;
  remainingMs = phaseMs(p);
  state = kIdle;
}

void onTimeClick(lv_event_t *) {
  switch (state) {
    case kIdle:
    case kPaused:
      endAt = millis() + remainingMs;
      state = kRunning;
      break;
    case kRunning:
      remainingMs = remaining();
      state = kPaused;
      break;
    case kAlarm:
      stopAlarm();
      startPhase(phase == kFocus ? kBreak : kFocus);
      break;
  }
  haptics::play(haptics::kSharpClick);
  render();
}

void onTimeLongPress(lv_event_t *) {
  stopAlarm();
  toIdle(kFocus);
  haptics::play(haptics::kDoubleClick);
  render();
}

void onLenClick(lv_event_t *e) {
  editing = static_cast<Phase>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  haptics::play(haptics::kTick);
  render();
}

void onKnob(int32_t slow, int32_t fast) {
  if (state == kAlarm) {  // any turn silences the alarm like a tap
    onTimeClick(nullptr);
    return;
  }
  if (state == kRunning) return;
  int m = minutes[editing] + slow + fast * kFastStepMin;
  m = constrain(m, kMinMinutes, kMaxMinutes);
  if (m == minutes[editing]) return;
  minutes[editing] = m;
  prefs.putInt(editing == kFocus ? "focus" : "break", m);
  if (editing == phase) remainingMs = phaseMs(phase);  // restart the edited phase
  haptics::play(haptics::kTick);
  render();
}

// Runs always, so the timer and the alarm work on any page.
void background(lv_timer_t *) {
  const uint32_t now = millis();
  if (state == kRunning && remaining() == 0) {
    if (phase == kFocus) ++focusDone;
    remainingMs = 0;
    state = kAlarm;
    alarmStart = now;
    lv_obj_set_style_bg_color(flash, phaseColor(phase), 0);
    lv_label_set_text(flashLabel, phase == kFocus ? "FOCUS DONE\ntake a break" : "BREAK OVER\nback to focus");
    lv_obj_clear_flag(flash, LV_OBJ_FLAG_HIDDEN);
    Serial.printf("[pomodoro] %s finished\n", phase == kFocus ? "focus" : "break");
  }
  if (state == kAlarm) {
    const uint32_t elapsed = now - alarmStart;
    const uint32_t t = elapsed % kAlarmPeriodMs;
    if (elapsed >= kAlarmTimeoutMs) {
      // Quiet again; the timer page keeps showing "tap for break/focus".
      if (!lv_obj_has_flag(flash, LV_OBJ_FLAG_HIDDEN)) stopAlarm();
    } else {
      setAlarmOutput(t < 400 || (t >= 600 && t < 1000));
    }
  }
}

void onFlashClick(lv_event_t *) {
  if (state == kAlarm) onTimeClick(nullptr);
}

void tick() { render(); }

void create(lv_obj_t *page) {
  prefs.begin("pomodoro", false);
  minutes[kFocus] = constrain(prefs.getInt("focus", kDefaultFocusMin), kMinMinutes, kMaxMinutes);
  minutes[kBreak] = constrain(prefs.getInt("break", kDefaultBreakMin), kMinMinutes, kMaxMinutes);
  toIdle(kFocus);

  ring = lv_arc_create(page);
  lv_obj_set_size(ring, 340, 340);
  lv_obj_center(ring);
  lv_arc_set_rotation(ring, 270);
  lv_arc_set_bg_angles(ring, 0, 360);
  lv_arc_set_range(ring, 0, 1000);
  lv_obj_remove_style(ring, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(ring, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(ring, 12, LV_PART_MAIN);
  lv_obj_set_style_arc_width(ring, 12, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(ring, lv_palette_darken(LV_PALETTE_GREY, 4), LV_PART_MAIN);

  phaseLabel = lv_label_create(page);
  lv_obj_set_style_text_font(phaseLabel, &lv_font_montserrat_28, 0);
  lv_obj_align(phaseLabel, LV_ALIGN_CENTER, 0, -80);

  timeLabel = lv_label_create(page);
  lv_obj_set_style_text_font(timeLabel, &lv_font_montserrat_48, 0);
  lv_obj_add_flag(timeLabel, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_ext_click_area(timeLabel, 30);
  lv_obj_add_event_cb(timeLabel, onTimeClick, LV_EVENT_SHORT_CLICKED, nullptr);
  lv_obj_add_event_cb(timeLabel, onTimeLongPress, LV_EVENT_LONG_PRESSED, nullptr);
  lv_obj_align(timeLabel, LV_ALIGN_CENTER, 0, -20);

  hintLabel = lv_label_create(page);
  lv_obj_set_style_text_font(hintLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(hintLabel, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_obj_align(hintLabel, LV_ALIGN_CENTER, 0, 22);

  countLabel = lv_label_create(page);
  lv_obj_set_style_text_font(countLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(countLabel, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_obj_align(countLabel, LV_ALIGN_TOP_MID, 0, 42);

  for (int p = 0; p < 2; ++p) {
    lv_obj_t *l = lv_label_create(page);
    lv_obj_set_style_text_font(l, &lv_font_montserrat_20, 0);
    lv_obj_set_style_border_side(l, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_color(l, phaseColor(static_cast<Phase>(p)), 0);
    lv_obj_set_style_pad_hor(l, 4, 0);
    lv_obj_add_flag(l, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_ext_click_area(l, 16);
    lv_obj_add_event_cb(l, onLenClick, LV_EVENT_CLICKED,
                        reinterpret_cast<void *>(static_cast<intptr_t>(p)));
    lv_obj_align(l, LV_ALIGN_CENTER, p == kFocus ? -55 : 55, 75);
    lenLabels[p] = l;
  }

  // Alarm overlay: on the top layer so it shows on any page; tap anywhere to
  // stop the alarm and start the next phase.
  flash = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(flash);
  lv_obj_set_size(flash, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_opa(flash, LV_OPA_20, 0);
  lv_obj_add_flag(flash, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_add_flag(flash, LV_OBJ_FLAG_HIDDEN);
  lv_obj_add_event_cb(flash, onFlashClick, LV_EVENT_CLICKED, nullptr);
  flashLabel = lv_label_create(flash);
  lv_obj_set_style_text_font(flashLabel, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_color(flashLabel, lv_color_white(), 0);
  lv_obj_set_style_text_align(flashLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_center(flashLabel);

  render();
  lv_timer_create(background, kTimerMs, nullptr);
}

}  // namespace

const core::App app = {
    .name = "pomodoro",
    .create = create,
    .onShow = render,
    .onHide = nullptr,
    .onKnob = onKnob,
    .tick = tick,
};

}  // namespace apps::pomodoro

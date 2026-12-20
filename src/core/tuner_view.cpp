#include "core/tuner_view.h"

#include <Arduino.h>
#include <math.h>

#include "hal/haptics.h"

namespace core {
namespace {

constexpr int kArcStepDeg = 12;  // ring marker movement per detent

void formatFreq(char *buf, size_t len, int64_t hz) {
  const long long mhz = hz / 1000000;
  const long long khz = (hz / 1000) % 1000;
  const long long rest = hz % 1000;
  snprintf(buf, len, "%lld.%03lld.%03lld", mhz, khz, rest);
}

int powerOf(int32_t stepHz) {
  int p = 0;
  while (stepHz >= 10) {
    stepHz /= 10;
    ++p;
  }
  return p;
}

}  // namespace

void TunerView::formatStep(char *buf, size_t len, int32_t hz) {
  if (hz >= 1000000 && hz % 1000000 == 0)
    snprintf(buf, len, "%ld MHz", static_cast<long>(hz / 1000000));
  else if (hz >= 1000 && hz % 1000 == 0)
    snprintf(buf, len, "%ld kHz", static_cast<long>(hz / 1000));
  else
    snprintf(buf, len, "%ld Hz", static_cast<long>(hz));
}

lv_color_t TunerView::modeColor(const char *mode) {
  if (strstr(mode, "FM")) return lv_palette_main(LV_PALETTE_GREEN);
  if (strstr(mode, "AM")) return lv_palette_main(LV_PALETTE_AMBER);
  if (strstr(mode, "SB")) return lv_palette_main(LV_PALETTE_LIGHT_BLUE);
  if (strstr(mode, "CW")) return lv_palette_main(LV_PALETTE_PURPLE);
  if (strstr(mode, "DIG") || strstr(mode, "FSK")) return lv_palette_main(LV_PALETTE_TEAL);
  return lv_palette_main(LV_PALETTE_GREY);
}

void TunerView::renderFreq() {
  char buf[24];
  formatFreq(buf, sizeof(buf), freq_);
  const int len = strlen(buf);
  lv_obj_set_style_text_font(freqRow_, len > 11 ? &lv_font_montserrat_40 : &lv_font_montserrat_48,
                             0);
  const int selPower = powerOf(step_);
  int32_t base = 1;
  for (int i = 0; i < selPower; ++i) base *= 10;
  const bool times5 = step_ / base == 5;
  const lv_color_t selColor = lv_palette_main(times5 ? LV_PALETTE_AMBER : LV_PALETTE_CYAN);
  const lv_color_t normal = live_ ? lv_color_white() : lv_palette_main(LV_PALETTE_GREY);

  int power = 0;
  for (int slot = kFreqChars - 1; slot >= 0; --slot) {
    const int idx = len - (kFreqChars - slot);
    lv_obj_t *c = freqChars_[slot];
    if (idx < 0) {
      lv_obj_add_flag(c, LV_OBJ_FLAG_HIDDEN);
      charPower_[slot] = -1;
      continue;
    }
    lv_obj_clear_flag(c, LV_OBJ_FLAG_HIDDEN);
    const char text[2] = {buf[idx], '\0'};
    lv_label_set_text(c, text);
    const bool digit = buf[idx] != '.';
    charPower_[slot] = digit ? power++ : -1;
    const bool sel = false;  // digit selection removed (fixed step)
    (void)selPower;
    lv_obj_set_style_text_color(c, sel ? selColor : normal, 0);
    lv_obj_set_style_border_color(c, selColor, 0);
    lv_obj_set_style_border_width(c, sel ? 3 : 0, 0);
  }
}

void TunerView::onDigit(lv_event_t *e) {
  lv_obj_t *label = lv_event_get_target(e);
  auto *self = static_cast<TunerView *>(lv_obj_get_user_data(label));
  const int slot = static_cast<int>(reinterpret_cast<intptr_t>(lv_event_get_user_data(e)));
  const int p = self->charPower_[slot];
  if (p < 0) return;
  int32_t base = 1;
  for (int i = 0; i < p; ++i) base *= 10;
  int32_t next = base;
  // Tapping the selected digit toggles 1x / 5x (not on the GHz digit: int32).
  if (powerOf(self->step_) == p && p < 9) next = (self->step_ == base) ? base * 5 : base;
  self->setStep(next);
  if (self->onStepChanged_) self->onStepChanged_(next);
  haptics::play(haptics::kSharpClick);
}

void TunerView::setFrequency(int64_t hz, bool live) {
  if (hz == freq_ && live == live_) return;
  freq_ = hz;
  live_ = live;
  renderFreq();
}

void TunerView::setStep(int32_t stepHz) {
  if (stepHz <= 0 || stepHz == step_) return;
  step_ = stepHz;
  if (freq_ >= 0) renderFreq();  // else the next setFrequency() draws
}

void TunerView::setMode(const char *mode) {
  const char *m = (mode && mode[0]) ? mode : "";
  if (strcmp(m, mode_) == 0) return;
  strlcpy(mode_, m, sizeof(mode_));
  lv_label_set_text(modeLabel_, m[0] ? m : "--");
  lv_obj_set_style_bg_color(modeLabel_, m[0] ? modeColor(m) : lv_palette_darken(LV_PALETTE_GREY, 3),
                            0);
}

void TunerView::setUnitLine(const char *text) {
  if (strcmp(lv_label_get_text(unitLabel_), text) != 0) lv_label_set_text(unitLabel_, text);
}

void TunerView::setStatus(const char *text, lv_color_t color) {
  if (strcmp(lv_label_get_text(statusLabel_), text) != 0) lv_label_set_text(statusLabel_, text);
  lv_obj_set_style_text_color(statusLabel_, color, 0);
}

void TunerView::setMeter(int value, const char *text) {
  if (value > 100) value = 100;
  if (value < 0) value = -1;

  // Peak hold: jumps up with the signal, then decays exponentially toward
  // the current reading with a 5 s time constant.
  constexpr float kPeakTauMs = 5000.0f;
  const uint32_t now = millis();
  if (value < 0) {
    peak_ = 0;
  } else if (value >= peak_) {
    peak_ = value;
  } else {
    const float dt = static_cast<float>(now - peakAt_);
    peak_ = value + (peak_ - value) * expf(-dt / kPeakTauMs);
  }
  peakAt_ = now;
  const int barW = lv_obj_get_content_width(meterBar_) > 0 ? lv_obj_get_width(meterBar_) : 150;
  const int px = value < 0 ? -1 : static_cast<int>(peak_ * (barW - 2) / 100.0f + 0.5f);
  if (px != peakPx_) {
    peakPx_ = px;
    if (px >= 0) lv_obj_set_x(peakMark_, px);
  }
  // Same colour as the bar.
  if (value >= 0)
    lv_obj_set_style_bg_color(
        peakMark_, lv_palette_main(value > 64 ? LV_PALETTE_RED : LV_PALETTE_GREEN), 0);
  if (value == meter_ && (value < 0 || strcmp(lv_label_get_text(meterLabel_), text) == 0)) return;
  meter_ = value;
  if (value < 0) {
    lv_obj_add_flag(meterBar_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(meterLabel_, LV_OBJ_FLAG_HIDDEN);
    return;
  }
  lv_obj_clear_flag(meterBar_, LV_OBJ_FLAG_HIDDEN);
  lv_obj_clear_flag(meterLabel_, LV_OBJ_FLAG_HIDDEN);
  lv_bar_set_value(meterBar_, value, LV_ANIM_OFF);
  lv_obj_set_style_bg_color(meterBar_,
                            lv_palette_main(value > 64 ? LV_PALETTE_RED : LV_PALETTE_GREEN),  // > S9 (54 of 84 dB)
                            LV_PART_INDICATOR);
  lv_label_set_text(meterLabel_, text ? text : "");
}

void TunerView::knobFeedback(int32_t detents) {
  if (detents == 0) return;
  haptics::play(haptics::kTick);
  ringAngle_ = ((ringAngle_ + detents * kArcStepDeg) % 360 + 360) % 360;
  lv_arc_set_angles(ring_, ringAngle_, (ringAngle_ + 14) % 360);
}

void TunerView::create(lv_obj_t *page, const char *title, int32_t stepHz,
                       StepChangedCb onStepChanged) {
  step_ = stepHz > 0 ? stepHz : 500;
  onStepChanged_ = onStepChanged;

  // Decorative ring; its marker moves with the knob.
  ring_ = lv_arc_create(page);
  lv_obj_set_size(ring_, 344, 344);
  lv_obj_center(ring_);
  lv_arc_set_bg_angles(ring_, 0, 360);
  lv_arc_set_angles(ring_, ringAngle_, ringAngle_ + 14);
  lv_obj_remove_style(ring_, nullptr, LV_PART_KNOB);
  lv_obj_clear_flag(ring_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_style_arc_width(ring_, 6, LV_PART_MAIN);
  lv_obj_set_style_arc_width(ring_, 10, LV_PART_INDICATOR);
  lv_obj_set_style_arc_color(ring_, lv_palette_darken(LV_PALETTE_GREY, 4), LV_PART_MAIN);
  lv_obj_set_style_arc_color(ring_, lv_palette_main(LV_PALETTE_CYAN), LV_PART_INDICATOR);

  lv_obj_t *t = lv_label_create(page);
  lv_obj_set_style_text_font(t, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(t, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_label_set_text(t, title);
  lv_obj_align(t, LV_ALIGN_TOP_MID, 0, 42);

  modeLabel_ = lv_label_create(page);
  lv_obj_set_style_text_font(modeLabel_, &lv_font_montserrat_28, 0);
  lv_obj_set_style_text_color(modeLabel_, lv_color_black(), 0);
  lv_obj_set_style_bg_opa(modeLabel_, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(modeLabel_, 8, 0);
  lv_obj_set_style_pad_hor(modeLabel_, 14, 0);
  lv_obj_set_style_pad_ver(modeLabel_, 2, 0);
  lv_obj_align(modeLabel_, LV_ALIGN_CENTER, 0, -78);

  freqRow_ = lv_obj_create(page);
  lv_obj_remove_style_all(freqRow_);
  lv_obj_set_size(freqRow_, LV_SIZE_CONTENT, LV_SIZE_CONTENT);
  lv_obj_set_flex_flow(freqRow_, LV_FLEX_FLOW_ROW);
  lv_obj_set_flex_align(freqRow_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_END, LV_FLEX_ALIGN_END);
  lv_obj_set_style_text_font(freqRow_, &lv_font_montserrat_48, 0);
  lv_obj_clear_flag(freqRow_, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_align(freqRow_, LV_ALIGN_CENTER, 0, -10);
  for (int i = 0; i < kFreqChars; ++i) {
    lv_obj_t *c = lv_label_create(freqRow_);
    lv_label_set_text(c, "0");
    lv_obj_set_user_data(c, this);
    lv_obj_set_style_border_side(c, LV_BORDER_SIDE_BOTTOM, 0);
    lv_obj_set_style_border_width(c, 0, 0);
    freqChars_[i] = c;
  }

  unitLabel_ = lv_label_create(page);
  lv_obj_set_style_text_font(unitLabel_, &lv_font_montserrat_20, 0);
  lv_obj_set_style_text_color(unitLabel_, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_label_set_text(unitLabel_, "MHz");
  lv_obj_align(unitLabel_, LV_ALIGN_CENTER, 0, 34);

  // S-meter: thin bar with the S value to its right, hidden until used.
  meterBar_ = lv_bar_create(page);
  lv_obj_set_size(meterBar_, 150, 10);
  lv_bar_set_range(meterBar_, 0, 100);
  lv_obj_set_style_bg_color(meterBar_, lv_palette_darken(LV_PALETTE_GREY, 3), LV_PART_MAIN);
  lv_obj_set_style_anim_time(meterBar_, 0, 0);
  lv_obj_align(meterBar_, LV_ALIGN_CENTER, -20, 66);
  lv_obj_add_flag(meterBar_, LV_OBJ_FLAG_HIDDEN);
  peakMark_ = lv_obj_create(meterBar_);
  lv_obj_remove_style_all(peakMark_);
  lv_obj_set_size(peakMark_, 2, 10);
  lv_obj_set_style_bg_opa(peakMark_, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(peakMark_, lv_color_white(), 0);
  lv_obj_clear_flag(peakMark_, LV_OBJ_FLAG_CLICKABLE);
  lv_obj_set_pos(peakMark_, 0, 0);
  meterLabel_ = lv_label_create(page);
  lv_obj_set_style_text_font(meterLabel_, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(meterLabel_, lv_color_white(), 0);
  lv_label_set_text(meterLabel_, "");
  lv_obj_align_to(meterLabel_, meterBar_, LV_ALIGN_OUT_RIGHT_MID, 8, 0);
  lv_obj_add_flag(meterLabel_, LV_OBJ_FLAG_HIDDEN);

  statusLabel_ = lv_label_create(page);
  lv_obj_set_style_text_font(statusLabel_, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_align(statusLabel_, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_width(statusLabel_, 250);
  lv_label_set_long_mode(statusLabel_, LV_LABEL_LONG_WRAP);
  lv_label_set_text(statusLabel_, "");
  lv_obj_align(statusLabel_, LV_ALIGN_CENTER, 0, 96);

  freq_ = 0;
  renderFreq();
}

}  // namespace core

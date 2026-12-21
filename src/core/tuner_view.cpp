#include "core/tuner_view.h"

#include <Arduino.h>
#include <math.h>

#include "core/ui.h"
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

}  // namespace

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
  // Inherited by all 13 digit labels and relayouts the row: only on change.
  ui::setTextFont(freqRow_, len > 11 ? &lv_font_montserrat_40 : &lv_font_montserrat_48);
  const lv_color_t color = live_ ? lv_color_white() : lv_palette_main(LV_PALETTE_GREY);

  for (int slot = kFreqChars - 1; slot >= 0; --slot) {
    const int idx = len - (kFreqChars - slot);
    lv_obj_t *c = freqChars_[slot];
    if (idx < 0) {
      ui::setHidden(c, true);
      continue;
    }
    ui::setHidden(c, false);
    const char text[2] = {buf[idx], '\0'};
    ui::setText(c, text);  // most digits stay the same while tuning
    ui::setTextColor(c, color);
  }
}

void TunerView::setFrequency(int64_t hz, bool live) {
  if (hz == freq_ && live == live_) return;
  freq_ = hz;
  live_ = live;
  renderFreq();
}

void TunerView::setMode(const char *mode) {
  const char *m = (mode && mode[0]) ? mode : "";
  if (strcmp(m, mode_) == 0) return;
  strlcpy(mode_, m, sizeof(mode_));
  ui::setText(modeLabel_, m[0] ? m : "--");
  lv_obj_set_style_bg_color(modeLabel_, m[0] ? modeColor(m) : lv_palette_darken(LV_PALETTE_GREY, 3),
                            0);
}

void TunerView::setUnitLine(const char *text) {
  ui::setText(unitLabel_, text);
}

void TunerView::setStatus(const char *text, lv_color_t color) {
  // Called every tick: unchanged values must not invalidate the label.
  ui::setText(statusLabel_, text);
  ui::setTextColor(statusLabel_, color);
}

void TunerView::hideMeter() {
  peakDb_ = -1;
  if (meter_ < 0) return;
  meter_ = -1;
  peakPx_ = -1;
  ui::setHidden(meterBar_, true);
  ui::setHidden(meterLabel_, true);
}

void TunerView::setMeter(int db) {
  if (db < 0) db = 0;
  if (db > kMeterFullDb) db = kMeterFullDb;

  // Peak hold: jumps up with the signal, stays there for 1 s, then drops to
  // the current reading and holds the highest level from there on.
  constexpr uint32_t kPeakHoldMs = 1000;
  const uint32_t now = millis();
  if (db >= peakDb_ || now - peakAt_ >= kPeakHoldMs) {
    peakDb_ = db;
    peakAt_ = now;
  }

  // Colours: green up to S9, red above (54 of 84 dB).
  auto color = [](int d) { return lv_palette_main(d > kS9Db ? LV_PALETTE_RED : LV_PALETTE_GREEN); };

  const int barW = lv_obj_get_content_width(meterBar_) > 0 ? lv_obj_get_width(meterBar_) : 150;
  const int px = (peakDb_ * (barW - 2) + kMeterFullDb / 2) / kMeterFullDb;
  if (px != peakPx_) {
    peakPx_ = px;
    lv_obj_set_x(peakMark_, px);
    ui::setBgColor(peakMark_, color(peakDb_));
    // The text shows the held peak, S0..S9 in 6 dB steps, then dB over S9.
    char t[16];
    if (peakDb_ <= kS9Db) snprintf(t, sizeof(t), "S%d", peakDb_ / 6);
    else snprintf(t, sizeof(t), "S9+%d", peakDb_ - kS9Db);
    ui::setText(meterLabel_, t);
  }

  const int value = db * 100 / kMeterFullDb;
  if (value == meter_) return;
  if (meter_ < 0) {
    ui::setHidden(meterBar_, false);
    ui::setHidden(meterLabel_, false);
  }
  meter_ = value;
  lv_bar_set_value(meterBar_, value, LV_ANIM_OFF);
  ui::setBgColor(meterBar_, color(db), LV_PART_INDICATOR);
}

void TunerView::knobFeedback(int32_t detents) {
  if (detents == 0) return;
  haptics::play(haptics::kTick);
  ringAngle_ = ((ringAngle_ + detents * kArcStepDeg) % 360 + 360) % 360;
  lv_arc_set_angles(ring_, ringAngle_, (ringAngle_ + 14) % 360);
}

void TunerView::create(lv_obj_t *page, const char *title) {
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

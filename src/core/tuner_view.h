#pragma once

#include <lvgl.h>
#include <stdint.h>

// Shared receiver/transceiver tuning screen used by the radio apps:
//  - frequency drawn one character per label; tapping a digit selects the
//    tuning step (10^n Hz; tapping the selected digit again toggles 1x / 5x)
//  - mode pill, unit/bandwidth line, status text, ring marker that follows
//    the knob
// The app owns the step value (usually in NVS); the view reports changes.
namespace core {

class TunerView {
 public:
  using StepChangedCb = void (*)(int32_t stepHz);

  void create(lv_obj_t *page, const char *title, int32_t stepHz, StepChangedCb onStepChanged);

  // Each call re-renders only what changed.
  void setFrequency(int64_t hz, bool live);
  void setMode(const char *mode);  // nullptr or "" shows "--"
  void setUnitLine(const char *text);
  void setStatus(const char *text, lv_color_t color);
  void setStep(int32_t stepHz);
  // Signal meter bar, 0..100; negative hides it. `text` e.g. "S7".
  void setMeter(int value, const char *text);
  int32_t step() const { return step_; }

  // Ring marker + haptic tick for knob detents.
  void knobFeedback(int32_t detents);

  // Forces a full redraw on the next set*() calls (e.g. on page show).
  void invalidate() {
    freq_ = -1;
    mode_[0] = '\x01';
    mode_[1] = '\0';
  }

  // Fast turning uses the selected step, slow turning a tenth of it.
  static int32_t fineStep(int32_t step) { return step >= 10 ? step / 10 : 1; }
  static void formatStep(char *buf, size_t len, int32_t hz);
  static lv_color_t modeColor(const char *mode);

 private:
  static constexpr int kFreqChars = 13;  // "9.999.999.999"

  static void onDigit(lv_event_t *e);
  void renderFreq();

  lv_obj_t *ring_ = nullptr;
  lv_obj_t *modeLabel_ = nullptr;
  lv_obj_t *freqRow_ = nullptr;
  lv_obj_t *freqChars_[kFreqChars] = {};
  int8_t charPower_[kFreqChars] = {};  // decimal power of each slot, -1 = separator
  lv_obj_t *unitLabel_ = nullptr;
  lv_obj_t *statusLabel_ = nullptr;
  lv_obj_t *meterBar_ = nullptr;
  lv_obj_t *meterLabel_ = nullptr;
  int meter_ = -2;
  lv_obj_t *peakMark_ = nullptr;  // peak hold marker on the meter bar
  float peak_ = 0;                // 0..100, decays toward the reading (tau 5 s)
  uint32_t peakAt_ = 0;           // millis() of the last peak update
  int peakPx_ = -1;
  int ringAngle_ = 270;

  StepChangedCb onStepChanged_ = nullptr;
  int32_t step_ = 500;
  int64_t freq_ = -1;
  bool live_ = false;
  char mode_[16] = "\x01";  // impossible value: first setMode() always draws
};

}  // namespace core

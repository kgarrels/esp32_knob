#pragma once

#include <lvgl.h>
#include <stdint.h>

// Shared receiver/transceiver tuning screen used by the radio apps:
//  - frequency drawn one character per label (only changed digits redraw)
//  - mode pill, unit/bandwidth line, status text, S-meter with peak hold,
//    ring marker that follows the knob
// Also defines the tuning steps all radio apps use.
namespace core {

class TunerView {
 public:
  // Tuning per detent: fast turning (see knob::kFastIntervalMs) and slow
  // turning. Retunes snap to the step grid.
  static constexpr int32_t kFastStepHz = 1000;
  static constexpr int32_t kSlowStepHz = 100;

  void create(lv_obj_t *page, const char *title);

  // Each call re-renders only what changed.
  void setFrequency(int64_t hz, bool live);
  void setMode(const char *mode);  // nullptr or "" shows "--"
  void setUnitLine(const char *text);
  void setStatus(const char *text, lv_color_t color);
  // Signal meter bar, 0..100; negative hides it. `text` e.g. "S7".
  void setMeter(int value, const char *text);

  // Ring marker + haptic tick for knob detents.
  void knobFeedback(int32_t detents);

  // Forces a full redraw on the next set*() calls (e.g. on page show).
  void invalidate() {
    freq_ = -1;
    mode_[0] = '\x01';
    mode_[1] = '\0';
  }

  static lv_color_t modeColor(const char *mode);

 private:
  static constexpr int kFreqChars = 13;  // "9.999.999.999"

  void renderFreq();

  lv_obj_t *ring_ = nullptr;
  lv_obj_t *modeLabel_ = nullptr;
  lv_obj_t *freqRow_ = nullptr;
  lv_obj_t *freqChars_[kFreqChars] = {};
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

  int64_t freq_ = -1;
  bool live_ = false;
  char mode_[16] = "\x01";  // impossible value: first setMode() always draws
};

}  // namespace core

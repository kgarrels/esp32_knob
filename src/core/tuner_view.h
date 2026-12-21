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
  // S-meter: `db` is the signal in dB above S0 (S9 = 54 dB, 6 dB per S
  // unit); the bar spans S0..S9+30. The text shows the held peak.
  static constexpr int kS9Db = 54;
  static constexpr int kMeterFullDb = 84;
  void setMeter(int db);
  void hideMeter();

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
  int peakDb_ = -1;               // held peak in dB over S0, 1 s, then back to the reading
  uint32_t peakAt_ = 0;           // millis() when the held peak was set
  int peakPx_ = -1;
  int ringAngle_ = 270;

  int64_t freq_ = -1;
  bool live_ = false;
  char mode_[16] = "\x01";  // impossible value: first setMode() always draws
};

}  // namespace core

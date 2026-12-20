#include "apps/qmx/qmx_app.h"

#include <Arduino.h>

#include "apps/qmx/qmx_cat.h"
#include "core/tuner_view.h"
#include "hal/haptics.h"

namespace apps::qmx {
namespace {

// Fixed tuning: fast turning 1 kHz per detent, slow 100 Hz.
constexpr int32_t kStepHz = 1000;


using cat::Link;

core::TunerView view;


// Horizontal swipe (from the launcher): left = band down, right = band up.
uint32_t bandMsgUntil = 0;
int lastBandDir = 0;

void onSwipeX(int dir) {
  lastBandDir = dir;
  cat::bandStep(dir);
  haptics::play(haptics::kSharpClick);
  bandMsgUntil = millis() + 1500;
}

void refresh() {
  const cat::Status s = cat::status();
  const bool live = s.link == Link::Connected && s.synced;
  view.setFrequency(s.displayFreq, live);
  view.setMode(live ? s.mode : nullptr);
  view.setUnitLine("MHz");
  // S-meter: QMX reports dB; S0..S9 is 6 dB per S unit, then dB over S9.
  if (live && s.smeterDb >= 0 && !s.tx) {
    const int db = s.smeterDb;
    char t[16];
    if (db <= 54) snprintf(t, sizeof(t), "S%d", db / 6);
    else snprintf(t, sizeof(t), "S9+%d", db - 54);
    view.setMeter(db * 100 / 84, t);  // full scale = S9+30
  } else {
    view.setMeter(-1, nullptr);
  }

  char text[160];
  lv_color_t color = lv_palette_main(LV_PALETTE_ORANGE);
  switch (s.link) {
    case Link::Off:
      snprintf(text, sizeof(text), "starting USB host");
      break;
    case Link::NoDevice:
      snprintf(text, sizeof(text), "connect the QMX+ by USB-C");
      break;
    case Link::Connected:
      if (!s.synced) {
        snprintf(text, sizeof(text), "QMX+ connected\nwaiting for CAT reply");
      } else if (s.tx) {
        color = lv_palette_main(LV_PALETTE_RED);
        snprintf(text, sizeof(text), LV_SYMBOL_UP " TRANSMIT");
      } else {
        color = lv_palette_main(LV_PALETTE_GREEN);
        snprintf(text, sizeof(text), LV_SYMBOL_OK " QMX+ RX");
      }
      break;
  }
  if (millis() < bandMsgUntil)
    snprintf(text, sizeof(text), "band %s", lastBandDir > 0 ? "up " LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT " down");
  view.setStatus(text, color);
}

void onKnob(int32_t slow, int32_t fast) {
  const int32_t step = view.step();
  cat::addSteps(fast, step);
  cat::addSteps(slow, core::TunerView::fineStep(step));
  view.knobFeedback(slow + fast);
}

void onShow() {
  cat::begin();
  cat::setActive(true);  // the S3's USB port becomes host while shown
  view.invalidate();
}

// Leaving the page releases the USB port (back to USB serial / flashing).
void onHide() { cat::setActive(false); }

void create(lv_obj_t *page) {
  view.create(page, "QMX+", kStepHz, nullptr);
}

}  // namespace

const core::App app = {
    .name = "qmx",
    .create = create,
    .onShow = onShow,
    .onHide = onHide,
    .onKnob = onKnob,
    .tick = refresh,
    .onSwipeX = onSwipeX,
};

}  // namespace apps::qmx

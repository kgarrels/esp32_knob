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


// Horizontal swipe: left = band down, right = band up (vertical swipes switch
// apps in the launcher). Read straight from the touch input in tick(): LVGL's
// gesture events don't reach the page reliably inside the tileview.
lv_indev_t *touch = nullptr;
bool swipeDown = false;
lv_point_t swipeStart, swipeLast;
uint32_t bandMsgUntil = 0;
int lastBandDir = 0;

void pollSwipe() {
  if (!touch) {
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
      if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) touch = i;
    if (!touch) return;
  }
  const bool pressed = touch->proc.state == LV_INDEV_STATE_PRESSED;
  lv_point_t p;
  lv_indev_get_point(touch, &p);
  if (pressed && !swipeDown) {
    swipeDown = true;
    swipeStart = swipeLast = p;
  } else if (pressed) {
    swipeLast = p;
  } else if (swipeDown) {
    swipeDown = false;
    const int dx = swipeLast.x - swipeStart.x;
    const int dy = swipeLast.y - swipeStart.y;
    if (abs(dx) > 70 && abs(dx) > 2 * abs(dy)) {
      lastBandDir = dx > 0 ? +1 : -1;
      cat::bandStep(lastBandDir);
      haptics::play(haptics::kSharpClick);
      bandMsgUntil = millis() + 1500;
    }
  }
}

void refresh() {
  pollSwipe();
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
      if (s.usbSeen)
        snprintf(text, sizeof(text), "USB %04x:%04x found\n%s", s.vid, s.pid,
                 s.detail[0] ? s.detail : "no serial port");
      else
        snprintf(text, sizeof(text), "no USB device (%d, retry %d)\n%s", s.devices, s.retries,
                 s.detail[0] ? s.detail : s.log[0] ? s.log : "bus quiet: flip plug? power?");
      break;
    case Link::Connected:
      if (!s.synced) {
        snprintf(text, sizeof(text), "%04x:%04x serial open\nno CAT reply: %lu B rx, %lu polls",
                 s.vid, s.pid, static_cast<unsigned long>(s.rxBytes),
                 static_cast<unsigned long>(s.polls));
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
    snprintf(text, sizeof(text), "band %s\n(%lu CAT errors)", lastBandDir > 0 ? "up " LV_SYMBOL_RIGHT : LV_SYMBOL_LEFT " down",
             static_cast<unsigned long>(s.catErrors));
  view.setStatus(text, color);
}

void onKnob(int32_t slow, int32_t fast) {
  const int32_t step = view.step();
  cat::addSteps(fast, step);
  cat::addSteps(slow, core::TunerView::fineStep(step));
  view.knobFeedback(slow + fast);
}

void onShow() {
  cat::begin();  // first visit: switch the S3's USB port to host mode
  view.invalidate();
}

void create(lv_obj_t *page) {
  view.create(page, "QMX+", kStepHz, nullptr);
}

}  // namespace

const core::App app = {
    .name = "qmx",
    .create = create,
    .onShow = onShow,
    .onHide = nullptr,
    .onKnob = onKnob,
    .tick = refresh,
};

}  // namespace apps::qmx

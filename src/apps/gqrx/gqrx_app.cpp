#include "apps/gqrx/gqrx_app.h"

#include <Arduino.h>

#include "apps/gqrx/gqrx_client.h"
#include "apps/gqrx/gqrx_config.h"
#include "core/tuner_view.h"
#include "core/wlan.h"

namespace apps::gqrx {
namespace {

// Fixed tuning: fast turning 1 kHz per detent, slow 100 Hz.
constexpr int32_t kStepHz = 1000;

using client::Link;

core::TunerView view;

void refresh() {
  const client::Status s = client::status();
  const bool connected = s.link == Link::Connected;
  view.setFrequency(s.displayFreq, connected && s.synced);

  view.setMode(connected ? s.mode : nullptr);
  char unit[40] = "MHz";
  if (connected && s.mode[0] && s.passband > 0)
    snprintf(unit, sizeof(unit), "MHz    BW %d.%d kHz", static_cast<int>(s.passband / 1000),
             static_cast<int>((s.passband % 1000) / 100));
  view.setUnitLine(unit);

  // S-meter from gqrx's signal strength. gqrx reports uncalibrated dBFS;
  // treat it as dBm with the usual S9 = -73 dBm, 6 dB per S unit.
  if (connected && s.synced && s.haveStrength) {
    const int db = static_cast<int>(lroundf(s.strength)) + 127;  // dB above S0
    char t[16];
    if (db <= 54) snprintf(t, sizeof(t), "S%d", db < 0 ? 0 : db / 6);
    else snprintf(t, sizeof(t), "S9+%d", db - 54);
    view.setMeter(db * 100 / 84, t);  // full scale = S9+30
  } else {
    view.setMeter(-1, nullptr);
  }

  const config::Settings cfg = config::get();
  char text[128];
  lv_color_t color = lv_palette_main(LV_PALETTE_ORANGE);
  switch (s.link) {
    case Link::NoWlanConfig:
      snprintf(text, sizeof(text), "No WLAN in include/secrets.h");
      break;
    case Link::WlanConnecting:
      snprintf(text, sizeof(text), LV_SYMBOL_WIFI " connecting to\n%s", core::wlan::ssid());
      break;
    case Link::NoHost:
      snprintf(text, sizeof(text), "Knob IP %s\nno gqrx host in secrets.h", s.ip);
      break;
    case Link::Connecting:
      snprintf(text, sizeof(text), "connecting to gqrx\n%s:%u", cfg.host.c_str(), cfg.port);
      break;
    case Link::Failed:
      color = lv_palette_main(LV_PALETTE_RED);
      snprintf(text, sizeof(text), "%s\nallow %s in gqrx remote ctrl", s.detail, s.ip);
      break;
    case Link::Connected:
      if (s.synced) {
        color = lv_palette_main(LV_PALETTE_GREEN);
        snprintf(text, sizeof(text), LV_SYMBOL_OK " gqrx %s", cfg.host.c_str());
      } else {
        snprintf(text, sizeof(text), "gqrx connected\nturn knob to sync");
      }
      break;
  }
  view.setStatus(text, color);
}

void onKnob(int32_t slow, int32_t fast) {
  const int32_t step = view.step();
  client::addSteps(fast, step);
  client::addSteps(slow, core::TunerView::fineStep(step));
  view.knobFeedback(slow + fast);
}

void onShow() { view.invalidate(); }

void create(lv_obj_t *page) {
  config::begin();
  client::begin();
  view.create(page, "gqrx", kStepHz, nullptr);
}

}  // namespace

const core::App app = {
    .name = "gqrx",
    .create = create,
    .onShow = onShow,
    .onHide = nullptr,
    .onKnob = onKnob,
    .tick = refresh,
};

}  // namespace apps::gqrx

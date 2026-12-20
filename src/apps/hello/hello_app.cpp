#include "apps/hello/hello_app.h"

#include <Arduino.h>

#include "core/ui.h"
#include "hal/battery.h"
#include "hal/haptics.h"

namespace apps::hello {
namespace {

lv_obj_t *countLabel = nullptr;
lv_obj_t *batBar = nullptr;
lv_obj_t *batLabel = nullptr;
uint32_t lastBat = 0;
int32_t count = 0;

void create(lv_obj_t *page) {
  lv_obj_t *hello = lv_label_create(page);
  lv_obj_set_style_text_font(hello, &lv_font_montserrat_28, 0);
  lv_label_set_text(hello, "Hello, world!");
  lv_obj_align(hello, LV_ALIGN_CENTER, 0, -10);

  countLabel = lv_label_create(page);
  lv_obj_set_style_text_font(countLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_color(countLabel, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_label_set_text(countLabel, "turn the knob");
  lv_obj_align(countLabel, LV_ALIGN_CENTER, 0, 30);

  // Battery indicator: bar + percentage, voltage underneath.
  battery::begin();
  batBar = lv_bar_create(page);
  lv_obj_set_size(batBar, 120, 16);
  lv_bar_set_range(batBar, 0, 100);
  lv_obj_set_style_bg_color(batBar, lv_palette_darken(LV_PALETTE_GREY, 3), LV_PART_MAIN);
  lv_obj_set_style_radius(batBar, 4, LV_PART_MAIN);
  lv_obj_set_style_radius(batBar, 4, LV_PART_INDICATOR);
  lv_obj_align(batBar, LV_ALIGN_CENTER, 0, -80);

  batLabel = lv_label_create(page);
  lv_obj_set_style_text_font(batLabel, &lv_font_montserrat_14, 0);
  lv_obj_set_style_text_align(batLabel, LV_TEXT_ALIGN_CENTER, 0);
  lv_obj_set_style_text_color(batLabel, lv_palette_main(LV_PALETTE_GREY), 0);
  lv_obj_align(batLabel, LV_ALIGN_CENTER, 0, -55);
}

void updateBattery() {
  const int pc = battery::percent();
  lv_bar_set_value(batBar, pc, LV_ANIM_OFF);
  const lv_palette_t pal = pc > 40 ? LV_PALETTE_GREEN : pc > 15 ? LV_PALETTE_AMBER : LV_PALETTE_RED;
  core::ui::setBgColor(batBar, lv_palette_main(pal), LV_PART_INDICATOR);
  const uint32_t mv = battery::milliVolts();
  core::ui::setTextFmt(batLabel, LV_SYMBOL_BATTERY_FULL " %d %%  %lu.%02lu V", pc,
                       static_cast<unsigned long>(mv / 1000),
                       static_cast<unsigned long>((mv % 1000) / 10));
}

void tick() {
  // tick() runs every 40 ms while the page is shown: sample every 200 ms,
  // redraw once a second.
  static uint32_t lastSample = 0;
  if (millis() - lastSample < 200) return;
  lastSample = millis();
  battery::sample();
  if (millis() - lastBat >= 1000) {
    lastBat = millis();
    updateBattery();
  }
}

void onShow() { lastBat = 0; }

void onKnob(int32_t slow, int32_t fast) {
  count += slow + fast;
  lv_label_set_text_fmt(countLabel, "knob: %ld", static_cast<long>(count));
  haptics::play(haptics::kTick);
}

}  // namespace

const core::App app = {
    .name = "hello",
    .create = create,
    .onShow = onShow,
    .onHide = nullptr,
    .onKnob = onKnob,
    .tick = tick,
};

}  // namespace apps::hello

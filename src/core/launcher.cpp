#include "core/launcher.h"

#include <Arduino.h>

#include "hal/input.h"
#include "hal/knob.h"

namespace core::launcher {
namespace {

constexpr uint32_t kTickMs = 40;
constexpr size_t kMaxApps = 8;
constexpr int kDotSize = 8;

const App *const *apps = nullptr;
size_t appCount = 0;
size_t active = 0;

lv_obj_t *tileview = nullptr;
lv_obj_t *dots[kMaxApps] = {};

void updateDots() {
  for (size_t i = 0; i < appCount; ++i) {
    lv_obj_set_style_bg_color(dots[i],
                              i == active ? lv_color_white() : lv_palette_darken(LV_PALETTE_GREY, 2),
                              0);
  }
}

void activate(size_t idx) {
  if (idx == active) return;
  if (apps[active]->onHide) apps[active]->onHide();
  active = idx;
  knob::takeDelta();  // turns made during the swipe belong to nobody
  if (apps[active]->onShow) apps[active]->onShow();
  updateDots();
  Serial.printf("[launcher] app '%s'\n", apps[active]->name);
}

void onTileChanged(lv_event_t *) {
  lv_obj_t *tile = lv_tileview_get_tile_act(tileview);
  for (size_t i = 0; i < appCount; ++i) {
    if (lv_obj_get_child(tileview, i) == tile) {
      activate(i);
      return;
    }
  }
}

void tick(lv_timer_t *) {
  const App *app = apps[active];
  int32_t slow, fast;
  knob::takeDelta(slow, fast);
  if ((slow || fast) && app->onKnob) app->onKnob(slow, fast);
  if (app->tick) app->tick();
}

}  // namespace

void begin(const App *const *list, size_t count) {
  apps = list;
  appCount = count > kMaxApps ? kMaxApps : count;
  input::setKnobToUi(false);  // apps get the knob through onKnob()
  lv_group_set_default(nullptr);

  lv_obj_t *scr = lv_scr_act();
  lv_obj_set_style_bg_color(scr, lv_color_black(), 0);

  tileview = lv_tileview_create(scr);
  lv_obj_set_size(tileview, LV_PCT(100), LV_PCT(100));
  lv_obj_set_style_bg_color(tileview, lv_color_black(), 0);
  lv_obj_set_scrollbar_mode(tileview, LV_SCROLLBAR_MODE_OFF);
  lv_obj_add_event_cb(tileview, onTileChanged, LV_EVENT_VALUE_CHANGED, nullptr);

  for (size_t i = 0; i < appCount; ++i) {
    lv_dir_t dir = LV_DIR_NONE;
    if (i > 0) dir = static_cast<lv_dir_t>(dir | LV_DIR_TOP);
    if (i + 1 < appCount) dir = static_cast<lv_dir_t>(dir | LV_DIR_BOTTOM);
    lv_obj_t *page = lv_tileview_add_tile(tileview, 0, i, dir);
    lv_obj_clear_flag(page, LV_OBJ_FLAG_SCROLLABLE);
    apps[i]->create(page);
  }

  // Page indicator on the right edge, on the top layer so it doesn't scroll.
  const int top = -(static_cast<int>(appCount) * (kDotSize + 6)) / 2;
  for (size_t i = 0; i < appCount; ++i) {
    lv_obj_t *d = lv_obj_create(lv_layer_top());
    lv_obj_remove_style_all(d);
    lv_obj_set_size(d, kDotSize, kDotSize);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(d, LV_OPA_COVER, 0);
    lv_obj_clear_flag(d, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(d, LV_ALIGN_RIGHT_MID, -12, top + static_cast<int>(i) * (kDotSize + 6));
    dots[i] = d;
  }
  if (appCount < 2) lv_obj_add_flag(lv_layer_top(), LV_OBJ_FLAG_HIDDEN);

  active = 0;
  updateDots();
  if (apps[0]->onShow) apps[0]->onShow();
  lv_timer_create(tick, kTickMs, nullptr);
}

}  // namespace core::launcher

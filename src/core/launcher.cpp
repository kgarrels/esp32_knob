#include "core/launcher.h"

#include <Arduino.h>

#include "hal/input.h"
#include "hal/touch.h"
#include "hal/knob.h"

namespace core::launcher {
namespace {

constexpr uint32_t kTickMs = 40;
constexpr uint32_t kSwipePollMs = 10;
constexpr int kSwipeMinPx = 40;  // finger travel for a swipe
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

// Swipes are read straight from the touch input: the tileview's own drag
// scrolling needed long, deliberate drags. Vertical = switch app (tileview
// scrolling is off, the tile change is animated), horizontal = app's
// onSwipeX.
lv_indev_t *touch = nullptr;

void showAppNext(int d) {
  const size_t idx = active + d;
  lv_obj_set_tile_id(tileview, 0, idx, LV_ANIM_ON);
  activate(idx);
}
bool touching = false;
bool handled = false;  // this touch already produced a swipe
lv_point_t touchStart, touchLast;

void swipe(int vert, int horiz) {
  handled = true;
  if (vert < 0 && active + 1 < appCount) showAppNext(+1);
  else if (vert > 0 && active > 0) showAppNext(-1);
  else if (horiz && apps[active]->onSwipeX) apps[active]->onSwipeX(horiz);
}


void pollSwipe(lv_timer_t *) {
  if (!touch) {
    for (lv_indev_t *i = lv_indev_get_next(nullptr); i; i = lv_indev_get_next(i))
      if (lv_indev_get_type(i) == LV_INDEV_TYPE_POINTER) touch = i;
    if (!touch) return;
  }
  const bool pressed = touch->proc.state == LV_INDEV_STATE_PRESSED;
  lv_point_t p;
  lv_indev_get_point(touch, &p);
  if (pressed && !touching) {
    touchStart = p;
    handled = false;
  }

  // The controller's own gesture recognition (works for quick flicks whose
  // coordinate stream is sparse). Finger up = next app.
  switch (touch::takeGesture()) {
    case touch::Gesture::Up: if (!handled) swipe(-1, 0); break;
    case touch::Gesture::Down: if (!handled) swipe(+1, 0); break;
    case touch::Gesture::Left: if (!handled) swipe(0, -1); break;
    case touch::Gesture::Right: if (!handled) swipe(0, +1); break;
    default: break;
  }

  if (pressed) {
    touching = true;
    touchLast = p;
    return;
  }
  if (!touching) return;
  touching = false;
  const int dx = touchLast.x - touchStart.x;
  const int dy = touchLast.y - touchStart.y;
  if (handled) return;
  if (abs(dy) >= kSwipeMinPx && abs(dy) > abs(dx)) swipe(dy < 0 ? -1 : +1, 0);
  else if (abs(dx) >= kSwipeMinPx && abs(dx) > abs(dy)) swipe(0, dx > 0 ? +1 : -1);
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
  lv_obj_clear_flag(tileview, LV_OBJ_FLAG_SCROLLABLE);  // see pollSwipe()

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
  lv_timer_create(pollSwipe, kSwipePollMs, nullptr);
}

}  // namespace core::launcher

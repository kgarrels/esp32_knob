#pragma once

#include <lvgl.h>
#include <stdint.h>

// One page of the launcher. Each app lives in its own folder under src/apps/
// and exports one `const core::App` describing it. Unused hooks stay nullptr.
namespace core {

struct App {
  const char *name;

  // Builds the app's UI into `page` (a full-screen 360x360 tile on a black
  // background). Called once at boot.
  void (*create)(lv_obj_t *page);

  // The page became visible / was swiped away.
  void (*onShow)();
  void (*onHide)();

  // Knob detents while the app is visible (positive = clockwise). `fast`
  // detents followed the previous one quickly (see knob::kFastIntervalMs).
  void (*onKnob)(int32_t slow, int32_t fast);

  // Called every few tens of ms while the app is visible.
  void (*tick)();

  // Horizontal swipe on the page: -1 = left, +1 = right. (Vertical swipes
  // switch apps.)
  void (*onSwipeX)(int dir) = nullptr;
};

}  // namespace core

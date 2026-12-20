#pragma once

#include <stddef.h>

#include "core/app.h"

// Multi-page app launcher: one full-screen page per app, stacked vertically.
// Swipe up / down to switch apps. Knob rotation goes to the visible app.
namespace core::launcher {

// Call once after the display and input drivers are up.
void begin(const App *const *apps, size_t count);

}  // namespace core::launcher

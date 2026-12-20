#pragma once

#include <lvgl.h>

// Registers LVGL input devices:
//  - touch panel as a pointer
//  - knob as an encoder (rotation), BOOT button as the encoder's press
namespace input {

// Call after display::begin(), touch::begin() and knob::begin().
// Returns the group that receives knob input.
lv_group_t *begin();

// true: knob rotation drives the LVGL group (focus / editing).
// false: rotation is left in knob::takeDelta() for the application.
void setKnobToUi(bool on);

}  // namespace input

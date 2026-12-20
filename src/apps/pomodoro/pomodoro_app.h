#pragma once

#include "core/app.h"

// Pomodoro timer: focus / break phases (default 25 / 5 min, adjustable with
// the knob while stopped, saved in NVS). Alarm: full-strength buzz bursts
// plus a flashing full-screen overlay; tap it anywhere to go on.
//  - tap the time: start / pause; while the alarm buzzes: stop it and start
//    the next phase
//  - long-press the time: reset to a fresh focus phase
//  - tap "Focus" or "Break" below, then turn the knob (stopped only) to set
//    its length; fast turning changes by 5 min
// The timer keeps running and alarms while another app is shown.
namespace apps::pomodoro {

extern const core::App app;

}  // namespace apps::pomodoro

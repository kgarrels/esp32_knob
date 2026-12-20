#pragma once

#include "core/app.h"

// gqrx remote: shows frequency, mode and link status; the knob retunes gqrx
// over its remote control TCP interface. Tapping a frequency digit selects
// the step (fast turning: full step, slow turning: a tenth).
namespace apps::gqrx {

extern const core::App app;

}  // namespace apps::gqrx

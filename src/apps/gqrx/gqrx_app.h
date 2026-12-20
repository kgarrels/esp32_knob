#pragma once

#include "core/app.h"

// gqrx remote: shows frequency, mode and link status; the knob retunes gqrx
// over its remote control TCP interface (fast turning 1 kHz per detent,
// slow turning 100 Hz).
namespace apps::gqrx {

extern const core::App app;

}  // namespace apps::gqrx

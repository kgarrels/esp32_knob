#pragma once

#include "core/app.h"

// QRP Labs QMX+ remote: frequency, mode, TX state and S-meter over CAT on USB
// (the knob is USB host). Same tuning as the gqrx app (1 kHz fast / 100 Hz
// slow); swipe left / right for band down / up.
//
// The USB host runs only while this page is shown; leaving it hands the port
// back to USB-Serial-JTAG (serial log and flashing work again).
namespace apps::qmx {

extern const core::App app;

}  // namespace apps::qmx

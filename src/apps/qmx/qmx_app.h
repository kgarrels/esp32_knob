#pragma once

#include "core/app.h"

// QRP Labs QMX+ remote: frequency, mode and TX state over CAT on USB (the knob
// is USB host). Same tuning as the gqrx app: tap a digit to pick the step,
// fast turning uses the step, slow turning a tenth of it.
//
// The USB host starts the first time this page is shown; after that the USB
// serial log and flashing over USB stop until the knob is reset.
namespace apps::qmx {

extern const core::App app;

}  // namespace apps::qmx

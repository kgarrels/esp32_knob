#pragma once

#include "core/app.h"

// ATC-style radar of the aircraft around EDFM (data from adsb.lol, see
// adsb_client.h). North up, 1-minute heading vectors, callsign
// and flight level next to each blip. Turn the knob to zoom 1..100 km.
namespace apps::radar {

extern const core::App app;

}  // namespace apps::radar

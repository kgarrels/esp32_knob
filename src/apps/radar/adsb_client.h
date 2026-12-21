#pragma once

#include <stdint.h>

// Aircraft around a fixed point from adsb.lol (free, no API key).
//
// Runs in its own FreeRTOS task and fetches only while the radar page is
// shown, every kIntervalMs. It always asks for kMaxRangeKm, so zooming the
// radar needs no new request. adsb.lol allows about 500 requests a day per
// IP, so keep the interval long; the radar dead-reckons in between.
namespace apps::radar::adsb {

// Centre of the radar: EDFM Mannheim City (49°28'22"N 8°30'51"E).
constexpr double kCenterLat = 49.472778;
constexpr double kCenterLon = 8.514167;
constexpr const char *kCenterName = "EDFM";

constexpr int kMaxRangeKm = 100;
constexpr uint32_t kIntervalMs = 30000;
constexpr int kMaxPlanes = 160;  // closest ones are kept

struct Plane {
  char hex[8];
  char callsign[9];   // flight, else registration, else hex
  char reg[12];       // registration, "" if unknown
  char type[6];       // ICAO type designator, "" if unknown
  char squawk[5];
  double lat, lon;
  uint32_t posMs;     // millis() when lat/lon were current
  float track;        // degrees, NAN if unknown
  float gs;           // knots, NAN if unknown
  int32_t alt;        // feet (baro)
  int16_t vs;         // feet/min
  int32_t selAlt;     // autopilot selected altitude (feet), 0 if unknown
  bool ground;
  bool hasAlt;
  bool emergency;     // squawk 7500/7600/7700
  bool military;      // dbFlags bit 0
};

enum class State : uint8_t { Idle, NoWlan, Loading, Ok, Error };

struct Snapshot {
  State state = State::Idle;
  uint32_t seq = 0;        // bumps on every new aircraft list
  uint32_t fetchedMs = 0;
  int count = 0;
  Plane planes[kMaxPlanes];
  char detail[48] = "";    // error text for State::Error
};

void begin();

// Fetch only while active (the radar page is shown). Activating fetches at
// once unless the last fetch is still fresh.
void setActive(bool active);

// Copies the latest data into `out` if its seq differs from `haveSeq`, else
// only the state and detail. Returns true when the aircraft list was copied.
bool snapshot(Snapshot &out, uint32_t haveSeq);

}  // namespace apps::radar::adsb

#pragma once

#include <stdint.h>

// gqrx remote control client (hamlib rigctld-style text protocol over TCP).
//
// Runs in its own FreeRTOS task: keeps a connection to the gqrx host from
// config, polls frequency ("f") and mode ("m"), and sends "F <hz>" for knob
// steps. All functions are safe to call from the LVGL task.
namespace apps::gqrx::client {


enum class Link : uint8_t {
  NoWlanConfig,    // no SSID in secrets.h
  WlanConnecting,  // waiting for WLAN
  NoHost,          // no gqrx host in secrets.h
  Connecting,      // TCP connect in progress
  Failed,          // last attempt failed, retrying (see detail)
  Connected,
};

struct Status {
  Link link = Link::NoWlanConfig;
  // False while gqrx refuses to report its frequency: some gqrx builds stay
  // silent until a client has sent one F command. The next knob turn then
  // tunes gqrx to `freq` (the last known frequency) plus the queued offset.
  bool synced = false;
  int64_t freq = 0;         // last frequency confirmed by gqrx (or stored one)
  int64_t displayFreq = 0;  // freq + offsets not yet confirmed
  char mode[16] = "";
  int32_t passband = 0;
  float strength = 0;      // signal strength in dBFS (l STRENGTH)
  bool haveStrength = false;
  char ip[16] = "";      // our own address
  char detail[96] = "";  // human readable reason for Failed
};

void begin();

// Queue a retune by `steps` * `stepHz` (positive = up). The result is snapped
// to a multiple of `stepHz` in the direction of travel, so all digits below
// the step become zero.
void addSteps(int32_t steps, int32_t stepHz);

Status status();

}  // namespace apps::gqrx::client

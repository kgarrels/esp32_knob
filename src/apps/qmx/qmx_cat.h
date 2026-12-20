#pragma once

#include <stdint.h>

// QRP Labs QMX / QMX+ CAT client over USB. The knob's ESP32-S3 acts as USB
// host and talks to the radio's first virtual COM port (CDC ACM).
//
// Protocol (QMX CAT manual, firmware 1.04_004): Kenwood TS-480 style,
// commands end with ';' and never contain CR/LF (a CR would switch the port
// to terminal mode). Used here:
//   IF;              -> IF<11-digit freq>...<tx><mode>...;  (polled)
//   FA<freq>;        set VFO A, no reply
//
// The USB host runs only while the QMX page is shown (setActive). Meanwhile
// the S3's native USB belongs to the host controller: no USB serial log and
// no flashing over USB until the page is left.
namespace apps::qmx::cat {

enum class Link : uint8_t {
  Off,        // begin() not called yet
  NoDevice,   // host running, no CDC device mounted
  Connected,  // radio mounted
};

struct Status {
  Link link = Link::Off;
  bool synced = false;      // a valid IF reply was received recently
  bool tx = false;
  int64_t freq = 0;         // last frequency reported by (or sent to) the radio
  int64_t displayFreq = 0;  // freq + queued steps
  char mode[8] = "";
  int smeterDb = -1;        // SM; reply, -1 = none yet

};

// Starts the CAT task (USB host stays off). Safe to call more than once.
void begin();

// Turns USB host mode on (page shown) or off (page hidden). While off the
// S3's USB is back to USB-Serial-JTAG: serial log and flashing work.
void setActive(bool on);

// Queue a retune by `steps` * `stepHz`, snapped to the step grid in the
// direction of travel (all digits below the step become zero).
void addSteps(int32_t steps, int32_t stepHz);

// Band up (+1) / down (-1) via the radio's BU; / BD; commands.
void bandStep(int dir);

Status status();

}  // namespace apps::qmx::cat

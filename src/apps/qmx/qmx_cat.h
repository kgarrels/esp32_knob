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
// The USB host is started by begin(). From then on the S3's native USB port
// belongs to the host controller: the USB serial log and flashing over USB
// stop until the next reset (to flash again, hold BOOT while plugging in).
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

  // USB diagnostics, shown on screen (the serial log is gone in host mode).
  bool usbSeen = false;     // a device answered on the bus (maybe not enumerated)
  bool usbMounted = false;  // a device finished enumeration
  uint16_t vid = 0, pid = 0;
  uint32_t rxBytes = 0;     // bytes received from the CDC port
  uint32_t polls = 0;       // IF; commands sent
  char detail[40] = "";     // last USB problem
  char log[72] = "";        // last USB-stack log line
  int devices = 0;
  int retries = 0;
  uint32_t catErrors = 0;   // "?;" replies
};

// Starts USB host mode and the CAT task. Safe to call more than once.
void begin();

// Queue a retune by `steps` * `stepHz`, snapped to the step grid in the
// direction of travel (all digits below the step become zero).
void addSteps(int32_t steps, int32_t stepHz);

// Band up (+1) / down (-1) via the radio's BU; / BD; commands.
void bandStep(int dir);

Status status();

}  // namespace apps::qmx::cat

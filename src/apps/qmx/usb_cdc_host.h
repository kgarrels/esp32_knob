#pragma once

#include <stddef.h>
#include <stdint.h>

// Minimal USB CDC-ACM host on the ESP-IDF USB Host Library.
//
// Used instead of the Arduino core's TinyUSB host because that one is built
// with a 256-byte enumeration buffer, too small for composite devices such as
// the QMX/QMX+ (USB sound card + several virtual COM ports): they fail to
// enumerate. The IDF stack handles configuration descriptors up to 3000 bytes.
//
// Opens the first CDC data interface (class 0x0A) of the first device that
// has one, sets 115200 8N1 and DTR/RTS on its control interface, and moves
// bytes over its bulk endpoints.
namespace apps::qmx::usbcdc {

struct Info {
  bool deviceSeen = false;  // some device enumerated since begin()
  bool open = false;        // CDC port open and usable
  uint16_t vid = 0, pid = 0;
  char detail[40] = "";     // last problem
};

// Installs the USB host (takes over the S3's USB PHY). Idempotent.
bool begin();

// Stops the USB host and hands the PHY back to USB-Serial-JTAG (serial log
// and flashing over USB work again). begin() can be called again later.
void end();

Info info();

// Non-blocking read of received bytes; returns the count copied.
size_t read(uint8_t *buf, size_t len);

// Sends `len` bytes; waits up to `timeoutMs` for the transfer. False if the
// port is not open or the transfer failed.
bool write(const uint8_t *buf, size_t len, uint32_t timeoutMs = 200);

}  // namespace apps::qmx::usbcdc

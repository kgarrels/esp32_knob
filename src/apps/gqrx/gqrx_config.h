#pragma once

#include <Arduino.h>

// gqrx app settings. The gqrx host is fixed at build time from
// include/secrets.h (git-ignored, see include/secrets.example.h); the last
// frequency is kept in NVS. Thread-safe.
namespace apps::gqrx::config {

constexpr int64_t kDefaultFreqHz = 100000000;  // used until gqrx has told us its frequency

struct Settings {
  String host;  // gqrx host name or IP
  uint16_t port = 7356;
};

void begin();

Settings get();

// Last frequency gqrx was tuned to. Used to resynchronise a gqrx that has not
// received any F command yet (it then refuses to report its frequency).
int64_t lastFreq();
void setLastFreq(int64_t hz);

}  // namespace apps::gqrx::config

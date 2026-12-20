#include "apps/gqrx/gqrx_config.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#error "include/secrets.h is missing: copy include/secrets.example.h and fill in your values"
#endif

#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

namespace apps::gqrx::config {
namespace {

constexpr const char *kNamespace = "knob";  // NVS keys kept from the single-app firmware

Preferences prefs;
SemaphoreHandle_t mutex = nullptr;
Settings current;
int64_t freq = kDefaultFreqHz;
int32_t step = kDefaultStepHz;

struct Lock {
  Lock() { xSemaphoreTake(mutex, portMAX_DELAY); }
  ~Lock() { xSemaphoreGive(mutex); }
};

}  // namespace

void begin() {
  mutex = xSemaphoreCreateMutex();
  prefs.begin(kNamespace, false);
  current.host = SECRET_GQRX_HOST;
  current.port = SECRET_GQRX_PORT;
  freq = prefs.getLong64("freq", kDefaultFreqHz);
  step = prefs.getInt("step", kDefaultStepHz);
  if (step <= 0) step = kDefaultStepHz;
  Serial.printf("[gqrx] host %s:%u, last freq %lld, step %ld\n", current.host.c_str(), current.port,
                freq, static_cast<long>(step));
}

Settings get() {
  Lock l;
  return current;
}

int64_t lastFreq() {
  Lock l;
  return freq;
}

void setLastFreq(int64_t hz) {
  Lock l;
  if (hz == freq) return;
  freq = hz;
  prefs.putLong64("freq", hz);
}

int32_t stepHz() {
  Lock l;
  return step;
}

void setStepHz(int32_t hz) {
  Lock l;
  if (hz <= 0 || hz == step) return;
  step = hz;
  prefs.putInt("step", hz);
}

}  // namespace apps::gqrx::config

#include "touch.h"

#include <Arduino.h>
#include <Wire.h>

#include "board_pins.h"

namespace touch {
namespace {

constexpr uint8_t kRegGesture = 0x01;     // followed by FingerNum, XposH, XposL, YposH, YposL
constexpr uint8_t kRegChipId = 0xA7;
constexpr uint8_t kRegDisAutoSleep = 0xFE;

bool writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(TOUCH_I2C_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool readRegs(uint8_t reg, uint8_t *buf, size_t len) {
  Wire.beginTransmission(TOUCH_I2C_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(static_cast<uint8_t>(TOUCH_I2C_ADDR), len) != len) return false;
  for (size_t i = 0; i < len; ++i) buf[i] = Wire.read();
  return true;
}

uint8_t lastRawGesture = 0;
volatile Gesture pending = Gesture::None;

}  // namespace

Gesture takeGesture() {
  const Gesture g = pending;
  pending = Gesture::None;
  return g;
}

bool begin() {
  pinMode(PIN_TOUCH_INT, INPUT_PULLUP);
  pinMode(PIN_TOUCH_RST, OUTPUT);
  digitalWrite(PIN_TOUCH_RST, LOW);
  delay(10);
  digitalWrite(PIN_TOUCH_RST, HIGH);
  delay(50);

  uint8_t id = 0;
  if (!readRegs(kRegChipId, &id, 1)) {
    Serial.println("[touch] CST816D not responding");
    return false;
  }
  Serial.printf("[touch] chip id 0x%02X\n", id);

  // Keep the controller awake so it always ACKs polling reads.
  writeReg(kRegDisAutoSleep, 0x01);
  return true;
}

bool read(int16_t &x, int16_t &y) {
  uint8_t g[6];
  if (!readRegs(kRegGesture, g, sizeof(g))) return false;
  // Gesture register latches the last gesture; report each new one once.
  // Raw frame is rotated 180 degrees: raw up = display down, etc.
  if (g[0] != lastRawGesture) {
    lastRawGesture = g[0];
    switch (g[0]) {
      case 0x01: pending = Gesture::Down; break;
      case 0x02: pending = Gesture::Up; break;
      case 0x03: pending = Gesture::Right; break;
      case 0x04: pending = Gesture::Left; break;
      default: break;
    }
  }
  const uint8_t *d = g + 1;
  if ((d[0] & 0x0F) == 0) return false;

  const int16_t rawX = ((d[1] & 0x0F) << 8) | d[2];
  const int16_t rawY = ((d[3] & 0x0F) << 8) | d[4];

  // Touch reports in the panel's native frame; the panel is mounted rotated
  // 180 degrees (MADCTL 0xC0), so mirror both axes.
  x = (LCD_WIDTH - 1) - rawX;
  y = (LCD_HEIGHT - 1) - rawY;
  return true;
}

}  // namespace touch

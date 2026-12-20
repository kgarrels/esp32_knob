#include "haptics.h"

#include <Arduino.h>
#include <Wire.h>

#include "board_pins.h"

namespace haptics {
namespace {

constexpr uint8_t kRegStatus = 0x00;
constexpr uint8_t kRegMode = 0x01;
constexpr uint8_t kRegLibrary = 0x03;
constexpr uint8_t kRegWaveSeq1 = 0x04;
constexpr uint8_t kRegWaveSeq2 = 0x05;
constexpr uint8_t kRegGo = 0x0C;
constexpr uint8_t kRegRtpInput = 0x02;
constexpr uint8_t kRegOdClamp = 0x17;

constexpr uint8_t kModeInternalTrigger = 0x00;
constexpr uint8_t kModeRtp = 0x05;

bool ready = false;
bool continuous = false;
uint8_t defaultOdClamp = 0x8C;

bool writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(HAPTIC_I2C_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool readReg(uint8_t reg, uint8_t &val) {
  Wire.beginTransmission(HAPTIC_I2C_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(static_cast<uint8_t>(HAPTIC_I2C_ADDR), static_cast<size_t>(1)) != 1)
    return false;
  val = Wire.read();
  return true;
}

}  // namespace

bool begin() {
  pinMode(PIN_HAPTIC_EN, OUTPUT);
  digitalWrite(PIN_HAPTIC_EN, HIGH);
  delay(2);

  Wire.beginTransmission(HAPTIC_I2C_ADDR);
  Wire.write(kRegStatus);
  if (Wire.endTransmission() != 0) {
    Serial.println("[haptics] DRV2605 not responding");
    return false;
  }

  ready = writeReg(kRegMode, 0x00)        // out of standby, internal trigger
          && writeReg(kRegLibrary, 0x01);  // ERM library A
  readReg(kRegOdClamp, defaultOdClamp);
  return ready;
}

void play(uint8_t effect) {
  if (!ready) return;
  writeReg(kRegWaveSeq1, effect);
  writeReg(kRegWaveSeq2, 0);  // end of sequence
  writeReg(kRegGo, 0x01);
}

void playSequence(std::initializer_list<uint8_t> effects) {
  if (!ready) return;
  constexpr uint8_t kWait100ms = 0x80 | 10;  // bit 7 = wait, units of 10 ms
  uint8_t slot = 0;
  for (uint8_t e : effects) {
    if (slot >= 7) break;
    if (slot > 0) writeReg(kRegWaveSeq1 + slot++, kWait100ms);
    if (slot >= 7) break;
    writeReg(kRegWaveSeq1 + slot++, e);
  }
  writeReg(kRegWaveSeq1 + slot, 0);  // end of sequence
  writeReg(kRegGo, 0x01);
}

void setContinuous(bool on) {
  if (!ready || on == continuous) return;
  continuous = on;
  if (on) {
    // Real-time playback at full scale, with the overdrive clamp opened up to
    // the supply: much stronger than the ROM effects. Use for short bursts.
    writeReg(kRegOdClamp, 0xFF);
    writeReg(kRegRtpInput, 0x7F);
    writeReg(kRegMode, kModeRtp);
  } else {
    writeReg(kRegRtpInput, 0x00);
    writeReg(kRegMode, kModeInternalTrigger);
    writeReg(kRegOdClamp, defaultOdClamp);
  }
}

}  // namespace haptics

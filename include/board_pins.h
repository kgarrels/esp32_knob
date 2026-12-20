#pragma once

// Pin map: Waveshare ESP32-S3-Knob-Touch-LCD-1.8, ESP32-S3 side.
//
// The board also carries a classic ESP32 (ESP32-U4WDH) that owns the audio DAC
// (PCM5100A), classic Bluetooth and the second encoder. The USB-C plug
// orientation selects which of the two MCUs is connected to the host.
//
// Source: Waveshare schematic + community-verified pinout
// (https://github.com/teetotum-rs/firmware/blob/main/docs/hardware/pins.md).

// --- Display: ST77916, 360x360, QSPI ---------------------------------------
#define PIN_LCD_CS        14
#define PIN_LCD_SCK       13
#define PIN_LCD_D0        15
#define PIN_LCD_D1        16
#define PIN_LCD_D2        17
#define PIN_LCD_D3        18
#define PIN_LCD_RST       21
#define PIN_LCD_BL        47

#define LCD_WIDTH         360
#define LCD_HEIGHT        360

// --- Shared I2C bus (touch + haptics) -------------------------------------
#define PIN_I2C_SDA       11
#define PIN_I2C_SCL       12
#define I2C_FREQ_HZ       400000

// --- Touch: CST816D @ 0x15 --------------------------------------------------
#define PIN_TOUCH_INT     9
#define PIN_TOUCH_RST     10
#define TOUCH_I2C_ADDR    0x15

// --- Knob -------------------------------------------------------------------
// Not a quadrature encoder: each direction pulses its own line low per detent.
#define PIN_KNOB_CW       8
#define PIN_KNOB_CCW      7

// --- Haptics: DRV2605 @ 0x5A ------------------------------------------------
// Output stage stays off until this pin is driven high.
#define PIN_HAPTIC_EN     38
#define HAPTIC_I2C_ADDR   0x5A

// --- Buttons ----------------------------------------------------------------
#define PIN_BOOT_BTN      0

// --- Battery sense (unverified, calibrate before relying on it) -------------
#define PIN_BAT_ADC       1
#define BAT_DIVIDER_RATIO 2.0f

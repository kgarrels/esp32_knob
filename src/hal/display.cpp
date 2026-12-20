#include "display.h"

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <esp_heap_caps.h>
#include <lvgl.h>

#include "board_pins.h"
#include "panel_init.h"

namespace display {
namespace {

constexpr uint32_t kQspiHz = 80000000;
constexpr uint32_t kBacklightPwmHz = 20000;
constexpr uint8_t kBacklightPwmBits = 8;
constexpr int kBufRows = 40;  // partial draw buffer height

Arduino_DataBus *bus = nullptr;
Arduino_GFX *gfx = nullptr;

lv_disp_draw_buf_t drawBuf;
lv_disp_drv_t dispDrv;

void flushCb(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *pixels) {
  const uint32_t w = area->x2 - area->x1 + 1;
  const uint32_t h = area->y2 - area->y1 + 1;
  // LV_COLOR_16_SWAP=1: pixels are already big-endian, so the bus sends the
  // draw buffer directly instead of byte-swapping it into a bounce buffer.
  gfx->draw16bitBeRGBBitmap(area->x1, area->y1, reinterpret_cast<uint16_t *>(pixels), w, h);
  lv_disp_flush_ready(drv);
}

// The ST77916 needs even-aligned window coordinates.
void rounderCb(lv_disp_drv_t *, lv_area_t *area) {
  area->x1 &= ~1;
  area->y1 &= ~1;
  area->x2 |= 1;
  area->y2 |= 1;
}

void logCb(const char *msg) { Serial.print(msg); }

lv_color_t *allocBuffer(size_t pixels) {
  // Prefer fast internal DMA-capable RAM, fall back to PSRAM.
  void *p = heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA);
  if (!p) p = heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM);
  return static_cast<lv_color_t *>(p);
}

}  // namespace

bool begin() {
  // Keep the backlight off until the panel shows a valid frame.
  ledcAttach(PIN_LCD_BL, kBacklightPwmHz, kBacklightPwmBits);
  ledcWrite(PIN_LCD_BL, 0);

  bus = new Arduino_ESP32QSPI(PIN_LCD_CS, PIN_LCD_SCK, PIN_LCD_D0, PIN_LCD_D1, PIN_LCD_D2,
                              PIN_LCD_D3);
  // Rotation 2 keeps MADCTL at 0xC0 (panel is mounted upside down).
  gfx = new Arduino_ST77916(bus, PIN_LCD_RST, /*rotation=*/2, /*ips=*/true, LCD_WIDTH, LCD_HEIGHT,
                            0, 0, 0, 0, knob_st77916_init_ops, sizeof(knob_st77916_init_ops));

  if (!gfx->begin(kQspiHz)) {
    Serial.println("[display] panel init failed");
    return false;
  }
  gfx->fillScreen(RGB565_BLACK);

  lv_init();
  lv_log_register_print_cb(logCb);

  const size_t bufPixels = static_cast<size_t>(LCD_WIDTH) * kBufRows;
  lv_color_t *buf1 = allocBuffer(bufPixels);
  lv_color_t *buf2 = allocBuffer(bufPixels);
  if (!buf1 || !buf2) {
    Serial.println("[display] draw buffer allocation failed");
    return false;
  }
  lv_disp_draw_buf_init(&drawBuf, buf1, buf2, bufPixels);

  lv_disp_drv_init(&dispDrv);
  dispDrv.hor_res = LCD_WIDTH;
  dispDrv.ver_res = LCD_HEIGHT;
  dispDrv.flush_cb = flushCb;
  dispDrv.rounder_cb = rounderCb;
  dispDrv.draw_buf = &drawBuf;
  lv_disp_drv_register(&dispDrv);

  setBrightness(200);
  return true;
}

void setBrightness(uint8_t level) { ledcWrite(PIN_LCD_BL, level); }

void loop() { lv_timer_handler(); }

}  // namespace display

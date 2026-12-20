#include "input.h"

#include <Arduino.h>

#include "board_pins.h"
#include "knob.h"
#include "touch.h"

namespace input {
namespace {

lv_indev_drv_t touchDrv;
lv_indev_drv_t knobDrv;
volatile bool knobToUi = true;

void touchRead(lv_indev_drv_t *, lv_indev_data_t *data) {
  int16_t x, y;
  if (touch::read(x, y)) {
    data->point.x = x;
    data->point.y = y;
    data->state = LV_INDEV_STATE_PRESSED;
  } else {
    data->state = LV_INDEV_STATE_RELEASED;
  }
}

void knobRead(lv_indev_drv_t *, lv_indev_data_t *data) {
  data->enc_diff = knobToUi ? static_cast<int16_t>(knob::takeDelta()) : 0;
  data->state = digitalRead(PIN_BOOT_BTN) == LOW ? LV_INDEV_STATE_PRESSED : LV_INDEV_STATE_RELEASED;
}

}  // namespace

lv_group_t *begin() {
  pinMode(PIN_BOOT_BTN, INPUT_PULLUP);

  lv_indev_drv_init(&touchDrv);
  touchDrv.type = LV_INDEV_TYPE_POINTER;
  touchDrv.read_cb = touchRead;
  lv_indev_drv_register(&touchDrv);

  lv_indev_drv_init(&knobDrv);
  knobDrv.type = LV_INDEV_TYPE_ENCODER;
  knobDrv.read_cb = knobRead;
  lv_indev_t *knobIndev = lv_indev_drv_register(&knobDrv);

  lv_group_t *group = lv_group_create();
  lv_group_set_default(group);
  lv_indev_set_group(knobIndev, group);
  return group;
}

void setKnobToUi(bool on) { knobToUi = on; }

}  // namespace input

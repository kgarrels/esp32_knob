#pragma once

// Change-only setters for widgets that are updated from periodic ticks.
//
// LVGL 8 does not compare values: lv_label_set_text() and every
// lv_obj_set_style_*() call invalidate the object (style calls also refresh
// the style cache and, for inherited or layout props, the children and the
// layout) even when nothing changed. Called every 40 ms that keeps the screen
// redrawing at 25 fps while idle. These wrappers skip unchanged values.

#include <lvgl.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

namespace core::ui {

inline void setText(lv_obj_t *label, const char *text) {
  if (strcmp(lv_label_get_text(label), text) != 0) lv_label_set_text(label, text);
}

inline void setTextFmt(lv_obj_t *label, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
inline void setTextFmt(lv_obj_t *label, const char *fmt, ...) {
  char buf[96];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);
  setText(label, buf);
}

inline void setHidden(lv_obj_t *obj, bool hidden) {
  if (lv_obj_has_flag(obj, LV_OBJ_FLAG_HIDDEN) == hidden) return;
  if (hidden) lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  else lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
}

namespace detail {
inline bool localEquals(lv_obj_t *obj, lv_style_prop_t prop, lv_style_selector_t sel,
                        const lv_style_value_t &v, bool isColor) {
  lv_style_value_t cur;
  if (lv_obj_get_local_style_prop(obj, prop, &cur, sel) != LV_RES_OK) return false;
  return isColor ? cur.color.full == v.color.full : cur.num == v.num && cur.ptr == v.ptr;
}

inline void setColor(lv_obj_t *obj, lv_style_prop_t prop, lv_color_t c, lv_style_selector_t sel) {
  lv_style_value_t v;
  v.color = c;
  if (!localEquals(obj, prop, sel, v, true)) lv_obj_set_local_style_prop(obj, prop, v, sel);
}
}  // namespace detail

inline void setTextColor(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel = 0) {
  detail::setColor(obj, LV_STYLE_TEXT_COLOR, c, sel);
}
inline void setBgColor(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel = 0) {
  detail::setColor(obj, LV_STYLE_BG_COLOR, c, sel);
}
inline void setArcColor(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel = 0) {
  detail::setColor(obj, LV_STYLE_ARC_COLOR, c, sel);
}
inline void setBorderColor(lv_obj_t *obj, lv_color_t c, lv_style_selector_t sel = 0) {
  detail::setColor(obj, LV_STYLE_BORDER_COLOR, c, sel);
}

inline void setBorderWidth(lv_obj_t *obj, lv_coord_t w, lv_style_selector_t sel = 0) {
  lv_style_value_t v = {};
  v.num = w;
  if (!detail::localEquals(obj, LV_STYLE_BORDER_WIDTH, sel, v, false))
    lv_obj_set_local_style_prop(obj, LV_STYLE_BORDER_WIDTH, v, sel);
}

inline void setTextFont(lv_obj_t *obj, const lv_font_t *font, lv_style_selector_t sel = 0) {
  lv_style_value_t v = {};
  v.ptr = font;
  if (!detail::localEquals(obj, LV_STYLE_TEXT_FONT, sel, v, false))
    lv_obj_set_local_style_prop(obj, LV_STYLE_TEXT_FONT, v, sel);
}

}  // namespace core::ui

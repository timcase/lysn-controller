#ifndef LYSN_UI_COMPONENTS_H
#define LYSN_UI_COMPONENTS_H

#include <stdbool.h>
#include <stddef.h>
#include "lvgl.h"

/* Building blocks shared by the screens. LVGL thread only. */

/* For example "-55 dBm (Good)" */
void ui_signal_text(char *out, size_t size, int rssi);

/* Give a screen the dark, non-scrolling canvas */
void ui_style_screen(lv_obj_t *screen);

lv_obj_t *ui_label_create(
    lv_obj_t *parent,
    const lv_font_t *font,
    lv_color_t color,
    const char *text);

/* A letter-spaced, secondary color section heading */
lv_obj_t *ui_heading_create(lv_obj_t *parent, const char *text);

/*
 * A touch sized text button, outlined or, if primary, filled.
 * LV_STATE_DISABLED dims it.
 */
lv_obj_t *ui_button_create(
    lv_obj_t *parent, const char *text, bool primary);

/* Mark a ui_button_create() button as destroying data */
void ui_button_set_destructive(lv_obj_t *button);

/* A full height, fixed width sidebar on the left */
lv_obj_t *ui_sidebar_create(lv_obj_t *screen);

/* The content panel to the right of the sidebar */
lv_obj_t *ui_panel_create(lv_obj_t *screen);

/* The scrollable column below a sidebar's header */
lv_obj_t *ui_sidebar_list_create(lv_obj_t *sidebar);

/*
 * A selectable sidebar row. LV_STATE_CHECKED marks the selection and
 * LV_STATE_DISABLED dims it.
 */
lv_obj_t *ui_list_button_create(lv_obj_t *list, const char *text);

#endif

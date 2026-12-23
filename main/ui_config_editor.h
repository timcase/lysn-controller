#ifndef LYSN_UI_CONFIG_EDITOR_H
#define LYSN_UI_CONFIG_EDITOR_H

#include "lvgl.h"

/*
 * Edit one saved setting, then persist it and restart, since services
 * read their configuration only at startup. LVGL thread only.
 */

typedef enum {
  UI_CONFIG_AZURACAST_URL,
  UI_CONFIG_LMS_URL,
  UI_CONFIG_COUNT,
} ui_config_field_t;

/* return_screen is loaded on cancel and must never be deleted */
void ui_config_editor_open(ui_config_field_t field,
    lv_obj_t *return_screen);

#endif

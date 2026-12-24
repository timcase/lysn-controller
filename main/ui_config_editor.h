#ifndef LYSN_UI_CONFIG_EDITOR_H
#define LYSN_UI_CONFIG_EDITOR_H

#include <stdbool.h>
#include <stddef.h>

#include "lvgl.h"

/*
 * Edit one saved setting, then persist it and restart, since services
 * read their configuration only at startup. LVGL thread only.
 */

typedef enum {
  UI_CONFIG_AZURACAST_URL,
  UI_CONFIG_LMS_URL,
  UI_CONFIG_LMS_PLAYER,  /* chosen from a list, not typed */
  UI_CONFIG_COUNT,
} ui_config_field_t;

/*
 * Set one field, persist it and schedule the restart. Writes what to
 * tell the user into message. On false nothing has changed; on true the
 * caller must stop accepting input.
 */
bool ui_config_save(ui_config_field_t field, const char *value,
    char *message, size_t size);

/*
 * As ui_config_save(), for the Wi-Fi network. An empty password means
 * an open network.
 */
bool ui_config_save_wifi(const char *ssid, const char *password,
    char *message, size_t size);

/* return_screen is loaded on cancel and must never be deleted */
void ui_config_editor_open(ui_config_field_t field,
    lv_obj_t *return_screen);

#endif

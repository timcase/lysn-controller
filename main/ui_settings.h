#ifndef LYSN_UI_SETTINGS_H
#define LYSN_UI_SETTINGS_H

#include "lvgl.h"

/*
 * The settings screen. The Wi-Fi network, LMS player and sleep
 * timeout can be chosen and server URLs edited; Device restarts or
 * resets the controller; About is read only. LVGL thread only.
 *
 * The screen and its refresh timer are created once and then kept, so
 * navigating only switches the active screen.
 */

/* return_screen is loaded by the back button and must never be deleted */
void ui_settings_create(lv_obj_t *return_screen);

void ui_settings_show(void);

#endif

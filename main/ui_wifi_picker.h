#ifndef LYSN_UI_WIFI_PICKER_H
#define LYSN_UI_WIFI_PICKER_H

#include "lvgl.h"

/*
 * A full screen list of Wi-Fi networks, with entry of hidden ones.
 * Choosing a network asks for its password; saving restarts the device,
 * since the network is read only at startup. LVGL thread only. The
 * screen and its timer exist only while it is open.
 */

/* return_screen is loaded on cancel and must never be deleted */
void ui_wifi_picker_open(lv_obj_t *return_screen);

#endif

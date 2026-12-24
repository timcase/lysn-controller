#ifndef LYSN_UI_PLAYER_PICKER_H
#define LYSN_UI_PLAYER_PICKER_H

#include "lvgl.h"

/*
 * A full screen list for choosing the LMS player, or automatic
 * discovery. Saving restarts the device, since the player is read only
 * at startup. LVGL thread only. The screen and its timer exist only
 * while it is open.
 */

/* return_screen is loaded on cancel and must never be deleted */
void ui_player_picker_open(lv_obj_t *return_screen);

#endif

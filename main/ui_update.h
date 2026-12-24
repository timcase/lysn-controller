#ifndef LYSN_UI_UPDATE_H
#define LYSN_UI_UPDATE_H

#include "lvgl.h"

/*
 * Firmware updates on the screen: the Device page section, the install
 * confirmation and progress screen, and the rollback notice. LVGL thread
 * only. All work happens in update_service.
 */

/*
 * Add the controls to the Device page. status_value is that page's value
 * label for the update status.
 */
void ui_update_create_section(lv_obj_t *page, lv_obj_t *status_value,
    lv_obj_t *settings_screen);

/* Bring the section up to date */
void ui_update_refresh(void);

/* Show the rollback notice over any screen, once, if there is one */
void ui_update_watch_rollback(void);

#endif

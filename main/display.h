#ifndef LYSN_DISPLAY_H
#define LYSN_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Turns the backlight off after a while without a touch, and on again at
 * the next one. That touch only wakes the screen: the UI never sees it.
 * Only the backlight sleeps; the ESP32 and every task keep running.
 *
 * The board can't dim its backlight, so there is no brightness control:
 * the panel's enable line is a plain output of the I/O expander.
 *
 * LVGL thread only, except display_init().
 */

/* Call once, after the LCD, LVGL and settings are initialized */
void display_init(void);

/*
 * Turn the screen on and keep it on until called with false. The sleep
 * timeout then counts from that moment.
 */
void display_keep_awake(bool keep);

/* Seconds, or 0 if the screen never sleeps */
uint32_t display_sleep_timeout(void);

/*
 * Persist a new timeout and apply it at once. On failure nothing
 * changes.
 */
esp_err_t display_save_sleep_timeout(uint32_t seconds);

#endif

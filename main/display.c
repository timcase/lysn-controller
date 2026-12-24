#include "display.h"

#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"
#include "lvgl.h"

#include "lvgl_port.h"
#include "settings.h"
#include "waveshare_rgb_lcd_port.h"

/*
 * The touch driver reports a release whenever it has no new data, so a
 * wake touch has only ended once this long has passed without contact.
 */
#define RELEASE_US (100LL * 1000)
/* How long to wait before repeating a failed backlight write */
#define RETRY_US (500LL * 1000)

/* The LCD port header has a TAG of its own */
static const char *LOG_TAG = "lysn_display";

static void (*read_touch)(lv_indev_drv_t *drv, lv_indev_data_t *data);

/* All of these belong to the LVGL task once display_init() returns */
static uint32_t timeout_s;
static int64_t active_us;     /* the latest touch or timeout change */
static int64_t failed_us;     /* the latest failed backlight write */
static bool wanted_on = true;
static bool backlight_on = true;
static bool waking;           /* hiding a wake touch from the UI */
static bool kept_awake;

/* Bring the backlight in line with wanted_on */
static void apply(int64_t now)
{
  if (backlight_on == wanted_on || now - failed_us < RETRY_US) {
    return;
  }

  esp_err_t err = wanted_on
    ? wavesahre_rgb_lcd_bl_on() : wavesahre_rgb_lcd_bl_off();

  if (err != ESP_OK) {
    ESP_LOGE(LOG_TAG, "Backlight write failed: %s", esp_err_to_name(err));
    failed_us = now;
    return;
  }

  backlight_on = wanted_on;
  ESP_LOGI(LOG_TAG, "Backlight %s", backlight_on ? "on" : "off");
}

/*
 * Stands in for the touch driver's read callback, which LVGL calls every
 * few tens of milliseconds, asleep or not.
 */
static void read_cb(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
  read_touch(drv, data);

  int64_t now = esp_timer_get_time();
  bool pressed = data->state == LV_INDEV_STATE_PRESSED;

  if (pressed) {
    /*
     * Judged by the real state, so that touches stay hidden for as long
     * as the screen is dark, even if turning it on has failed.
     */
    if (!backlight_on) {
      waking = true;
    }

    wanted_on = true;
    active_us = now;
  } else if (waking && now - active_us >= RELEASE_US) {
    waking = false;
  }

  if (kept_awake) {
    wanted_on = true;
    active_us = now;
  }

  if (waking) {
    data->state = LV_INDEV_STATE_RELEASED;
  } else if (!pressed && timeout_s != 0 &&
      now - active_us >= (int64_t)timeout_s * 1000000) {
    wanted_on = false;
  }

  apply(now);
}

static uint32_t saved_timeout(void)
{
  /* Only needed once, so not worth keeping in internal RAM */
  settings_t *settings = malloc(sizeof(*settings));
  uint32_t seconds = 0;

  if (settings == NULL) {
    return 0;
  }

  if (settings_get(settings) == ESP_OK) {
    seconds = settings->sleep_timeout_s;
  }

  /* The copy holds the Wi-Fi password too */
  memset(settings, 0, sizeof(*settings));
  free(settings);

  return seconds;
}

void display_init(void)
{
  timeout_s = saved_timeout();

  if (!lvgl_port_lock(-1)) {
    return;
  }

  /* The expander keeps its outputs across an ESP32 restart */
  if (wavesahre_rgb_lcd_bl_on() != ESP_OK) {
    ESP_LOGE(LOG_TAG, "Unable to turn on the backlight");
  }

  lv_indev_t *touch = lv_indev_get_next(NULL);

  while (touch != NULL &&
      lv_indev_get_type(touch) != LV_INDEV_TYPE_POINTER) {
    touch = lv_indev_get_next(touch);
  }

  if (touch != NULL) {
    active_us = esp_timer_get_time();
    read_touch = touch->driver->read_cb;
    touch->driver->read_cb = read_cb;
  } else {
    /* Without touch nothing could wake it, so it never sleeps */
    ESP_LOGW(LOG_TAG, "No touch input: display sleep is off");
  }

  lvgl_port_unlock();
}

void display_keep_awake(bool keep)
{
  kept_awake = keep;
  wanted_on = true;
  active_us = esp_timer_get_time();
  apply(active_us);
}

uint32_t display_sleep_timeout(void)
{
  return timeout_s;
}

esp_err_t display_save_sleep_timeout(uint32_t seconds)
{
  esp_err_t err = settings_set_sleep_timeout(seconds);

  if (err != ESP_OK) {
    return err;
  }

  err = settings_save();

  if (err != ESP_OK) {
    /* Keep memory in step with what is stored */
    settings_set_sleep_timeout(timeout_s);
    return err;
  }

  timeout_s = seconds;
  active_us = esp_timer_get_time();

  return ESP_OK;
}

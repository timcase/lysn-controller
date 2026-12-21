#include "ui.h"
#include "azuracast.h"
#include "waveshare_rgb_lcd_port.h"
#include "lms.h"
#include "esp_log.h"
#include <string.h>

static lv_obj_t *loading_label;

static lv_obj_t *station_label;
static lv_obj_t *playback_label;
static lv_obj_t *volume_label;

static void station_clicked_cb(lv_event_t *event)
{
  const azuracast_station_t *station =
    lv_event_get_user_data(event);

  if (!lms_play_url(station->listen_url)) {
    ESP_LOGW("lysn_ui", "Unable to queue playback command");
  }
}

static void create_status_panel(void)
{
    station_label = lv_label_create(lv_scr_act());
    lv_label_set_text(station_label, "Station: Unknown");
    lv_obj_align(station_label, LV_ALIGN_TOP_LEFT, 400, 40);

    playback_label = lv_label_create(lv_scr_act());
    lv_label_set_text(playback_label, "Status: Unknown");
    lv_obj_align(playback_label, LV_ALIGN_TOP_LEFT, 400, 80);

    volume_label = lv_label_create(lv_scr_act());
    lv_label_set_text(volume_label, "Volume: Unknown");
    lv_obj_align(volume_label, LV_ALIGN_TOP_LEFT, 400, 120);
}

static void status_timer_cb(lv_timer_t *timer)
{
    lms_status_t status;

    if (!lms_get_status(&status)) {
        return;
    }

    const char *station_name = "Unknown";

    for (size_t i = 0; i < azuracast_station_count(); i++) {
        const azuracast_station_t *station =
            azuracast_station_at(i);

        if (strcmp(station->listen_url, status.url) == 0) {
            station_name = station->name;
            break;
        }
    }

    const char *mode = "Unknown";

    if (!status.connected) {
        mode = "Disconnected";
    } else if (!status.powered) {
        mode = "Powered off";
    } else {
        switch (status.mode) {
            case LMS_MODE_PLAYING:
                mode = "Playing";
                break;
            case LMS_MODE_STOPPED:
                mode = "Stopped";
                break;
            case LMS_MODE_PAUSED:
                mode = "Paused";
                break;
            default:
                break;
        }
    }

    lv_label_set_text_fmt(station_label,
                          "Station: %s", station_name);

    lv_label_set_text_fmt(playback_label,
                          "Status: %s", mode);

    if (status.volume >= 0) {
        lv_label_set_text_fmt(volume_label,
                              "Volume: %d%%", status.volume);
    } else {
        lv_label_set_text(volume_label, "Volume: Unknown");
    }
}

static void catalog_timer_cb(lv_timer_t *timer)
{
  if (!azuracast_catalog_ready()) {
    return;
  }

  lv_timer_del(timer);
  lv_obj_del(loading_label);

  lv_obj_t *list = lv_list_create(lv_scr_act());

  lv_obj_set_size(list, 360, 440);
  lv_obj_align(list, LV_ALIGN_LEFT_MID, 20, 0);

  lv_list_add_text(list, "Stations");

  for (size_t i = 0; i < azuracast_station_count(); i++) {
    const azuracast_station_t *station =
      azuracast_station_at(i);

    lv_obj_t *button = lv_list_add_btn(
        list, NULL, station->name);

    lv_obj_add_event_cb(
        button,
        station_clicked_cb,
        LV_EVENT_CLICKED,
        (void *)station
        );
  }

  create_status_panel();
  lv_timer_create(status_timer_cb, 500, NULL);
}

void ui_init(void)
{
  if (lvgl_port_lock(-1)) {
    loading_label = lv_label_create(lv_scr_act());

    lv_label_set_text(loading_label, "Loading stations...");
    lv_obj_center(loading_label);

    lv_timer_create(catalog_timer_cb, 250, NULL);

    lvgl_port_unlock();
  }
}

#include "ui.h"
#include "azuracast.h"
#include "waveshare_rgb_lcd_port.h"
#include "lms.h"
#include "esp_log.h"
#include "esp_timer.h"
#include <string.h>
#include "artwork.h"

static lv_obj_t *loading_label;

static lv_obj_t *station_label;
static lv_obj_t *playback_label;
static lv_obj_t *volume_label;
static lv_obj_t *volume_slider;
static lv_obj_t *mute_button;
static lv_obj_t *mute_label;
static lv_obj_t *artist_label;
static lv_obj_t *title_label;
static lv_obj_t *album_label;
static lv_obj_t *progress_bar;
static lv_obj_t *progress_label;

static lv_obj_t *artwork_image;
static lv_img_dsc_t artwork_descriptor;

static char requested_artwork_url[512];
static char displayed_artwork_url[512];

static void station_clicked_cb(lv_event_t *event)
{
  const azuracast_station_t *station =
    lv_event_get_user_data(event);

  if (!lms_play_url(station->listen_url)) {
    ESP_LOGW("lysn_ui", "Unable to queue playback command");
  }
}

static void play_clicked_cb(lv_event_t *event)
{
  if (!lms_play()) {
    ESP_LOGW("lysn_ui", "Unable to queue play command");
  }
}

static void stop_clicked_cb(lv_event_t *event)
{
  if (!lms_stop()) {
    ESP_LOGW("lysn_ui", "Unable to queue stop command");
  }
}

static void volume_released_cb(lv_event_t *event)
{
  lv_obj_t *slider = lv_event_get_target(event);
  int volume = lv_slider_get_value(slider);

  if (!lms_set_volume(volume)) {
    ESP_LOGW("lysn_ui", "Unable to queue volume command");
  }
}

static void mute_clicked_cb(lv_event_t *event)
{
  lms_status_t status;

  if (!lms_get_status(&status)) {
    return;
  }

  if (!lms_set_muting(!status.muted)) {
    ESP_LOGW("lysn_ui", "Unable to queue mute command");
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

  lv_obj_t *play_button = lv_btn_create(lv_scr_act());
  lv_obj_set_size(play_button, 120, 50);
  lv_obj_align(play_button, LV_ALIGN_TOP_LEFT, 400, 180);
  lv_obj_add_event_cb(play_button, play_clicked_cb,
      LV_EVENT_CLICKED, NULL);

  lv_obj_t *play_text = lv_label_create(play_button);
  lv_label_set_text(play_text, "Play");
  lv_obj_center(play_text);

  lv_obj_t *stop_button = lv_btn_create(lv_scr_act());
  lv_obj_set_size(stop_button, 120, 50);
  lv_obj_align(stop_button, LV_ALIGN_TOP_LEFT, 540, 180);
  lv_obj_add_event_cb(stop_button, stop_clicked_cb,
      LV_EVENT_CLICKED, NULL);

  lv_obj_t *stop_text = lv_label_create(stop_button);
  lv_label_set_text(stop_text, "Stop");
  lv_obj_center(stop_text);

  volume_slider = lv_slider_create(lv_scr_act());

  lv_obj_set_size(volume_slider, 260, 20);
  lv_obj_align(volume_slider, LV_ALIGN_TOP_LEFT, 400, 280);

  lv_slider_set_range(volume_slider, 0, 100);
  lv_slider_set_value(volume_slider, 0, LV_ANIM_OFF);

  lv_obj_add_event_cb(volume_slider, volume_released_cb,
      LV_EVENT_RELEASED, NULL);

  mute_button = lv_btn_create(lv_scr_act());

  lv_obj_set_size(mute_button, 120, 50);
  lv_obj_align(mute_button, LV_ALIGN_TOP_LEFT, 400, 330);

  lv_obj_add_event_cb(mute_button, mute_clicked_cb,
      LV_EVENT_CLICKED, NULL);

  mute_label = lv_label_create(mute_button);
  lv_label_set_text(mute_label, "Mute");
  lv_obj_center(mute_label);

  lv_obj_add_state(mute_button, LV_STATE_DISABLED);

  artist_label = lv_label_create(lv_scr_act());
  lv_obj_set_width(artist_label, 380);
  lv_label_set_long_mode(artist_label, LV_LABEL_LONG_DOT);
  lv_label_set_text(artist_label, "Artist: Unknown");
  lv_obj_align(artist_label, LV_ALIGN_TOP_LEFT, 400, 390);

  title_label = lv_label_create(lv_scr_act());
  lv_obj_set_width(title_label, 380);
  lv_label_set_long_mode(title_label, LV_LABEL_LONG_DOT);
  lv_label_set_text(title_label, "Title: Unknown");
  lv_obj_align(title_label, LV_ALIGN_TOP_LEFT, 400, 415);

  album_label = lv_label_create(lv_scr_act());
  lv_obj_set_width(album_label, 380);
  lv_label_set_long_mode(album_label, LV_LABEL_LONG_DOT);
  lv_label_set_text(album_label, "Album: Unknown");
  lv_obj_align(album_label, LV_ALIGN_TOP_LEFT, 400, 440);

  progress_bar = lv_bar_create(lv_scr_act());
  lv_obj_set_size(progress_bar, 360, 12);
  lv_obj_align(progress_bar, LV_ALIGN_TOP_LEFT, 20, 380);
  lv_bar_set_range(progress_bar, 0, 100);
  lv_bar_set_value(progress_bar, 0, LV_ANIM_OFF);

  progress_label = lv_label_create(lv_scr_act());
  lv_label_set_text(progress_label, "0:00 / 0:00");
  lv_obj_align(progress_label, LV_ALIGN_TOP_LEFT, 20, 405);

  artwork_image = lv_img_create(lv_scr_act());
  lv_obj_align(artwork_image, LV_ALIGN_TOP_LEFT, 20, 20);
  lv_obj_add_flag(artwork_image, LV_OBJ_FLAG_HIDDEN);
}

static void status_timer_cb(lv_timer_t *timer)
{
  lms_status_t status;

  if (!lms_get_status(&status)) {
    return;
  }

  const char *station_name = "Unknown";
  int station_id = 0;

  for (size_t i = 0; i < azuracast_station_count(); i++) {
    const azuracast_station_t *station =
      azuracast_station_at(i);

    if (strcmp(station->listen_url, status.url) == 0) {
      station_name = station->name;
      station_id = station->id;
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


  if (status.volume >= 0 && status.volume <= 100) {
    lv_label_set_text_fmt(volume_label,
        "Volume: %d%%", status.volume);

    if (!lv_slider_is_dragged(volume_slider)) {
      lv_slider_set_value(volume_slider,
          status.volume,
          LV_ANIM_OFF);
    }
  } else {
    lv_label_set_text(volume_label, "Volume: Unknown");
  }

  lv_label_set_text(mute_label,
      status.muted ? "Unmute" : "Mute");

  if (status.connected && status.powered) {
    lv_obj_clear_state(mute_button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(mute_button, LV_STATE_DISABLED);
  }
  azuracast_now_playing_t np;

  if (station_id != 0 &&
      azuracast_get_now_playing(station_id, &np)) {

    lv_label_set_text_fmt(artist_label,
        "Artist: %s", np.artist[0] ? np.artist : "Unknown");

    lv_label_set_text_fmt(title_label,
        "Title: %s", np.title[0] ? np.title : "Unknown");

    lv_label_set_text_fmt(album_label,
        "Album: %s", np.album[0] ? np.album : "Unknown");

    // Track progress

    int duration = np.duration > 0 ? np.duration : 0;
    int64_t delta_us = esp_timer_get_time() - np.fetched_at_us;
    int delta_seconds = (int)(delta_us / 1000000);

    int elapsed = LV_CLAMP(0, np.elapsed + delta_seconds, duration);

    int progress = duration > 0
      ? (int)((int64_t)elapsed * 100 / duration)
      : 0;

    lv_bar_set_value(progress_bar, progress, LV_ANIM_OFF);

    lv_label_set_text_fmt(progress_label,
        "%d:%02d / %d:%02d",
        elapsed / 60, elapsed % 60,
        duration / 60, duration % 60);

    // Request artwork

    if (strcmp(requested_artwork_url, np.art_url) != 0) {
      if (artwork_request(np.art_url)) {
        strlcpy(requested_artwork_url,
            np.art_url,
            sizeof(requested_artwork_url));
      }
    }

    // Display artwork

    if (strcmp(displayed_artwork_url, np.art_url) != 0) {
      lv_obj_add_flag(artwork_image, LV_OBJ_FLAG_HIDDEN);

      if (artwork_get(np.art_url, &artwork_descriptor)) {
        lv_img_cache_invalidate_src(&artwork_descriptor);
        lv_img_set_src(artwork_image, &artwork_descriptor);
        lv_obj_clear_flag(artwork_image, LV_OBJ_FLAG_HIDDEN);

        strlcpy(displayed_artwork_url,
            np.art_url,
            sizeof(displayed_artwork_url));
      }
    } else if (displayed_artwork_url[0] != '\0') {
      lv_obj_clear_flag(artwork_image, LV_OBJ_FLAG_HIDDEN);
    }

  } else {
    lv_label_set_text(artist_label, "Artist: Unknown");
    lv_label_set_text(title_label, "Title: Unknown");
    lv_label_set_text(album_label, "Album: Unknown");

    lv_bar_set_value(progress_bar, 0, LV_ANIM_OFF);
    lv_label_set_text(progress_label, "--:-- / --:--");

    lv_obj_add_flag(artwork_image, LV_OBJ_FLAG_HIDDEN);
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

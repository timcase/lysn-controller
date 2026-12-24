#include "ui_settings.h"

#include <ctype.h>
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_idf_version.h"
#include "esp_timer.h"

#include "azuracast.h"
#include "device.h"
#include "display.h"
#include "lms.h"
#include "settings.h"
#include "ui_components.h"
#include "ui_config_editor.h"
#include "ui_player_picker.h"
#include "ui_text_entry.h"
#include "ui_update.h"
#include "ui_theme.h"
#include "ui_wifi_picker.h"
#include "wifi.h"

#define REFRESH_MS 500

#define CONTENT_MARGIN 28
#define CONTENT_TOP 66
#define CONTENT_WIDTH \
  (UI_SCREEN_WIDTH - UI_SIDEBAR_WIDTH - 2 * CONTENT_MARGIN)
#define KEY_WIDTH 160
#define VALUE_WIDTH (CONTENT_WIDTH - KEY_WIDTH)
#define EDIT_WIDTH 88
#define ACTION_WIDTH 200

typedef enum {
  CATEGORY_NETWORK,
  CATEGORY_AZURACAST,
  CATEGORY_PLAYER,
  CATEGORY_DISPLAY,
  CATEGORY_DEVICE,
  CATEGORY_ABOUT,
  CATEGORY_COUNT,
} category_t;

/* The rows whose values are filled in by the refresh functions */
typedef enum {
  ROW_SSID,
  ROW_WIFI_STATUS,
  ROW_IP,
  ROW_SIGNAL,
  ROW_MAC,
  ROW_SERVER_URL,
  ROW_SERVER_STATUS,
  ROW_STATIONS,
  ROW_LMS_URL,
  ROW_PLAYER_NAME,
  ROW_PLAYER_ID,
  ROW_PLAYER_STATUS,
  ROW_BRIGHTNESS,
  ROW_SLEEP,
  ROW_INSTALLED,
  ROW_UPDATE,
  ROW_FIRMWARE,
  ROW_IDF,
  ROW_UPTIME,
  ROW_MEMORY,
  ROW_COUNT,
} row_t;

static const struct {
  category_t category;
  const char *key;
} rows[ROW_COUNT] = {
  [ROW_SSID] = { CATEGORY_NETWORK, "Network name" },
  [ROW_WIFI_STATUS] = { CATEGORY_NETWORK, "Status" },
  [ROW_IP] = { CATEGORY_NETWORK, "IP address" },
  [ROW_SIGNAL] = { CATEGORY_NETWORK, "Signal strength" },
  [ROW_MAC] = { CATEGORY_NETWORK, "MAC address" },
  [ROW_SERVER_URL] = { CATEGORY_AZURACAST, "Server URL" },
  [ROW_SERVER_STATUS] = { CATEGORY_AZURACAST, "Status" },
  [ROW_STATIONS] = { CATEGORY_AZURACAST, "Stations" },
  [ROW_LMS_URL] = { CATEGORY_PLAYER, "LMS server URL" },
  [ROW_PLAYER_NAME] = { CATEGORY_PLAYER, "Player name" },
  [ROW_PLAYER_ID] = { CATEGORY_PLAYER, "Player ID" },
  [ROW_PLAYER_STATUS] = { CATEGORY_PLAYER, "Status" },
  [ROW_BRIGHTNESS] = { CATEGORY_DISPLAY, "Brightness" },
  [ROW_SLEEP] = { CATEGORY_DISPLAY, "Sleep timeout" },
  [ROW_INSTALLED] = { CATEGORY_DEVICE, "Firmware version" },
  [ROW_UPDATE] = { CATEGORY_DEVICE, "Update" },
  [ROW_FIRMWARE] = { CATEGORY_ABOUT, "Firmware" },
  [ROW_IDF] = { CATEGORY_ABOUT, "ESP-IDF" },
  [ROW_UPTIME] = { CATEGORY_ABOUT, "Uptime" },
  [ROW_MEMORY] = { CATEGORY_ABOUT, "Free memory" },
};

static const char *const category_names[CATEGORY_COUNT] = {
  [CATEGORY_NETWORK] = "Network",
  [CATEGORY_AZURACAST] = "AzuraCast",
  [CATEGORY_PLAYER] = "Player",
  [CATEGORY_DISPLAY] = "Display",
  [CATEGORY_DEVICE] = "Device",
  [CATEGORY_ABOUT] = "About",
};

static lv_obj_t *settings_screen;
static lv_obj_t *return_to;
static lv_obj_t *heading;
static lv_obj_t *read_only;
static lv_obj_t *category_buttons[CATEGORY_COUNT];
static lv_obj_t *pages[CATEGORY_COUNT];
static lv_obj_t *values[ROW_COUNT];
static lv_obj_t *sleep_choices;
static lv_obj_t *sleep_note;
static category_t selected = CATEGORY_NETWORK;

static const char *const sleep_labels[] = {
  "Never", "1 min", "5 min", "15 min", "30 min", "",
};
static const uint32_t sleep_seconds[] = { 0, 60, 300, 900, 1800 };
#define SLEEP_CHOICES \
  (sizeof(sleep_seconds) / sizeof(sleep_seconds[0]))
static const char sleep_hint[] =
  "The screen turns off after this long without a touch. The touch "
  "that wakes it does nothing else.";

/* Unchanged text is left alone so that it isn't redrawn */
static void set_value(row_t row, const char *text)
{
  if (strcmp(lv_label_get_text(values[row]), text) != 0) {
    lv_label_set_text(values[row], text);
  }
}

/* Show a timeout in its row and check its button, if it has one */
static void show_sleep_timeout(uint32_t seconds)
{
  char text[32];

  strlcpy(text, "Never", sizeof(text));

  if (seconds != 0 && seconds % 60 == 0) {
    snprintf(text, sizeof(text), "%" PRIu32 " %s", seconds / 60,
        seconds == 60 ? "minute" : "minutes");
  } else if (seconds != 0) {
    snprintf(text, sizeof(text), "%" PRIu32 " seconds", seconds);
  }

  set_value(ROW_SLEEP, text);
  lv_btnmatrix_clear_btn_ctrl_all(sleep_choices,
      LV_BTNMATRIX_CTRL_CHECKED);

  for (size_t i = 0; i < SLEEP_CHOICES; i++) {
    if (sleep_seconds[i] == seconds) {
      lv_btnmatrix_set_btn_ctrl(sleep_choices, i,
          LV_BTNMATRIX_CTRL_CHECKED);
    }
  }
}

static void refresh_network(void)
{
  wifi_info_t info;
  char signal[32] = "--";

  wifi_get_info(&info);

  if (info.has_rssi) {
    ui_signal_text(signal, sizeof(signal), info.rssi);
  }

  set_value(ROW_WIFI_STATUS,
      info.connected ? "Connected" : "Disconnected");
  set_value(ROW_IP, info.ip[0] ? info.ip : "--");
  set_value(ROW_SIGNAL, signal);
  set_value(ROW_MAC, info.mac[0] ? info.mac : "--");
}

static void refresh_azuracast(void)
{
  azuracast_server_t server = azuracast_server_status();
  const char *status = "Checking...";

  if (!wifi_is_connected()) {
    status = "Unavailable (no Wi-Fi)";
  } else if (server == AZURACAST_SERVER_AVAILABLE) {
    status = "Available";
  } else if (server == AZURACAST_SERVER_UNAVAILABLE) {
    status = "Unavailable";
  }

  set_value(ROW_SERVER_STATUS, status);

  /* The count is only stable once the catalog is ready */
  if (azuracast_catalog_ready()) {
    char count[16];

    snprintf(count, sizeof(count), "%u",
        (unsigned)azuracast_station_count());
    set_value(ROW_STATIONS, count);
  } else {
    set_value(ROW_STATIONS,
        server == AZURACAST_SERVER_AVAILABLE ? "0" : "Not loaded");
  }
}

static void refresh_player(void)
{
  lms_status_t player;
  bool online = wifi_is_connected();
  bool known = online && lms_get_status(&player);
  const char *status = "Connected";

  if (!online) {
    status = "Unavailable (no Wi-Fi)";
  } else if (!known) {
    status = "LMS unavailable";
  } else if (!player.connected) {
    status = "Player disconnected";
  } else if (!player.powered) {
    status = "Connected, powered off";
  }

  set_value(ROW_PLAYER_STATUS, status);
  set_value(ROW_PLAYER_NAME,
      known && player.player_name[0] ? player.player_name : "--");

  /* A configured ID is ready at once; otherwise LMS must report one */
  const char *id = lms_player_id();

  set_value(ROW_PLAYER_ID, id != NULL ? id : "Not discovered yet");
}

static void refresh_about(void)
{
  char text[64];
  uint64_t seconds = (uint64_t)esp_timer_get_time() / 1000000;

  snprintf(text, sizeof(text), "%" PRIu64 "d %02u:%02u:%02u",
      seconds / 86400,
      (unsigned)(seconds / 3600 % 24),
      (unsigned)(seconds / 60 % 60),
      (unsigned)(seconds % 60));
  set_value(ROW_UPTIME, text);

  snprintf(text, sizeof(text), "%u KB internal, %u KB PSRAM",
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024),
      (unsigned)(heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024));
  set_value(ROW_MEMORY, text);
}

/* Update the live values of the visible page */
static void refresh(void)
{
  switch (selected) {
    case CATEGORY_NETWORK:
      refresh_network();
      break;
    case CATEGORY_AZURACAST:
      refresh_azuracast();
      break;
    case CATEGORY_PLAYER:
      refresh_player();
      break;
    case CATEGORY_DEVICE:
      ui_update_refresh();
      break;
    case CATEGORY_ABOUT:
      refresh_about();
      break;
    default:
      break;
  }
}

static void refresh_timer_cb(lv_timer_t *timer)
{
  if (lv_scr_act() == settings_screen) {
    refresh();
  }
}

static void select_category(category_t category)
{
  selected = category;

  for (int i = 0; i < CATEGORY_COUNT; i++) {
    if (i == category) {
      lv_obj_add_state(category_buttons[i], LV_STATE_CHECKED);
      lv_obj_clear_flag(pages[i], LV_OBJ_FLAG_HIDDEN);
    } else {
      lv_obj_clear_state(category_buttons[i], LV_STATE_CHECKED);
      lv_obj_add_flag(pages[i], LV_OBJ_FLAG_HIDDEN);
    }
  }

  lv_obj_scroll_to_y(pages[category], 0, LV_ANIM_OFF);

  char title[16];

  strlcpy(title, category_names[category], sizeof(title));

  for (char *c = title; *c != '\0'; c++) {
    *c = (char)toupper((unsigned char)*c);
  }

  lv_label_set_text(heading, title);
  refresh();

  if (category == CATEGORY_ABOUT) {
    lv_obj_clear_flag(read_only, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(read_only, LV_OBJ_FLAG_HIDDEN);
  }
}

static void sleep_changed_cb(lv_event_t *event)
{
  uint16_t i = lv_btnmatrix_get_selected_btn(sleep_choices);

  if (i >= SLEEP_CHOICES) {
    return;
  }

  esp_err_t err = display_save_sleep_timeout(sleep_seconds[i]);

  if (err == ESP_OK) {
    lv_label_set_text(sleep_note, sleep_hint);
  } else if (err == ESP_ERR_INVALID_VERSION) {
    lv_label_set_text(sleep_note,
        "Not saved: the stored settings are from newer firmware.");
  } else {
    lv_label_set_text_fmt(sleep_note, "Not saved: storage error (%s).",
        esp_err_to_name(err));
  }

  lv_obj_set_style_text_color(sleep_note,
      err == ESP_OK ? UI_COLOR_SECONDARY : UI_COLOR_PRIMARY, 0);
  /* On failure this puts the previous choice back */
  show_sleep_timeout(display_sleep_timeout());
}

static void category_clicked_cb(lv_event_t *event)
{
  select_category((category_t)(uintptr_t)lv_event_get_user_data(event));
}

static void edit_clicked_cb(lv_event_t *event)
{
  ui_config_editor_open(
      (ui_config_field_t)(uintptr_t)lv_event_get_user_data(event),
      settings_screen);
}

static void select_player_clicked_cb(lv_event_t *event)
{
  ui_player_picker_open(settings_screen);
}

static void change_network_clicked_cb(lv_event_t *event)
{
  ui_wifi_picker_open(settings_screen);
}

static const char held_message[] =
    "New firmware is still being checked. Try again in a minute.";

static bool restart_confirmed(const char *text, const char *password,
    char *message, size_t size, void *context)
{
  if (device_held()) {
    snprintf(message, size, "%s", held_message);
    return false;
  }

  if (!device_restart()) {
    snprintf(message, size, "Could not restart. Turn the power off "
        "and on instead.");
    return false;
  }

  snprintf(message, size, "Restarting...");
  return true;
}

static bool reset_confirmed(const char *text, const char *password,
    char *message, size_t size, void *context)
{
  if (device_held()) {
    snprintf(message, size, "%s", held_message);
    return false;
  }

  esp_err_t err = device_factory_reset();

  if (err != ESP_OK) {
    snprintf(message, size, "Factory reset did not finish (%s), so the "
        "controller was not restarted. Try again.", esp_err_to_name(err));
    return false;
  }

  /* A retry is harmless, so leave the button usable if this fails */
  if (!device_restart()) {
    snprintf(message, size, "Settings reset. Turn the power off and on "
        "to finish.");
    return false;
  }

  snprintf(message, size, "Settings reset. Restarting...");
  return true;
}

static void restart_clicked_cb(lv_event_t *event)
{
  const ui_text_entry_config_t config = {
    .title = "RESTART CONTROLLER",
    .hint = "Restart now? Saved settings are kept.",
    .submit_label = "Restart",
    .submit = restart_confirmed,
  };

  ui_text_entry_open(&config, settings_screen);
}

static void factory_reset_clicked_cb(lv_event_t *event)
{
  const ui_text_entry_config_t config = {
    .title = "FACTORY RESET",
    .hint = "This resets the Wi-Fi network and password, the "
        "AzuraCast and LMS server addresses, the player choice and the "
        "display sleep timeout to the defaults built into this "
        "firmware, then restarts. It can't be undone. Old values are "
        "not securely erased from flash.",
    .submit_label = "Reset and restart",
    .destructive = true,
    .submit = reset_confirmed,
  };

  ui_text_entry_open(&config, settings_screen);
}

static void back_clicked_cb(lv_event_t *event)
{
  lv_scr_load(return_to);
}

static void create_sidebar(void)
{
  lv_obj_t *sidebar = ui_sidebar_create(settings_screen);

  // Return to now playing

  lv_obj_t *back = lv_btn_create(sidebar);
  lv_obj_remove_style_all(back);
  lv_obj_set_size(back,
      UI_SIDEBAR_WIDTH - 2 * UI_SPACE_3, UI_TOUCH_MIN);
  lv_obj_align(back, LV_ALIGN_TOP_LEFT, UI_SPACE_3, UI_SPACE_2);
  lv_obj_set_style_radius(back, UI_RADIUS_SMALL, 0);
  lv_obj_set_style_bg_color(back,
      UI_COLOR_SELECTED, LV_STATE_PRESSED);
  lv_obj_set_style_bg_opa(back, LV_OPA_COVER, LV_STATE_PRESSED);
  lv_obj_add_event_cb(back, back_clicked_cb, LV_EVENT_CLICKED, NULL);

  lv_obj_t *arrow = ui_label_create(
      back, UI_FONT_ICON, UI_COLOR_PRIMARY, LV_SYMBOL_LEFT);
  lv_obj_align(arrow, LV_ALIGN_LEFT_MID, UI_SPACE_3, 0);

  lv_obj_t *label = ui_label_create(
      back, UI_FONT_STATION, UI_COLOR_PRIMARY, "Now playing");
  lv_obj_align(label, LV_ALIGN_LEFT_MID, 40, 0);

  lv_obj_t *title = ui_heading_create(sidebar, "SETTINGS");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, 24, 72);

  // Categories

  lv_obj_t *list = ui_sidebar_list_create(sidebar);

  for (int i = 0; i < CATEGORY_COUNT; i++) {
    category_buttons[i] =
      ui_list_button_create(list, category_names[i]);

    lv_obj_add_event_cb(category_buttons[i], category_clicked_cb,
        LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  }
}

static lv_obj_t *create_page(lv_obj_t *panel)
{
  lv_obj_t *page = lv_obj_create(panel);
  lv_obj_remove_style_all(page);

  lv_obj_set_size(page, CONTENT_WIDTH, UI_SCREEN_HEIGHT - CONTENT_TOP);
  lv_obj_align(page, LV_ALIGN_TOP_LEFT, CONTENT_MARGIN, CONTENT_TOP);
  lv_obj_set_flex_flow(page, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_scroll_dir(page, LV_DIR_VER);

  return page;
}

static lv_obj_t *create_row(lv_obj_t *page, const char *key)
{
  lv_obj_t *row = lv_obj_create(page);
  lv_obj_remove_style_all(row);
  lv_obj_set_size(row, CONTENT_WIDTH, LV_SIZE_CONTENT);
  lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_style_pad_ver(row, UI_SPACE_4, 0);
  lv_obj_set_style_border_color(row, UI_COLOR_BORDER, 0);
  lv_obj_set_style_border_width(row, UI_BORDER_WIDTH, 0);
  lv_obj_set_style_border_side(row, LV_BORDER_SIDE_BOTTOM, 0);

  lv_obj_t *label = ui_label_create(
      row, UI_FONT_BODY, UI_COLOR_SECONDARY, key);
  lv_obj_align(label, LV_ALIGN_TOP_LEFT, 0, 0);

  lv_obj_t *value = ui_label_create(
      row, UI_FONT_BODY, UI_COLOR_PRIMARY, "--");
  lv_obj_set_width(value, VALUE_WIDTH);
  lv_label_set_long_mode(value, LV_LABEL_LONG_WRAP);
  lv_obj_align(value, LV_ALIGN_TOP_LEFT, KEY_WIDTH, 0);

  return value;
}

/* Put an Edit button at the right of the row holding value */
static void make_editable(lv_obj_t *value, ui_config_field_t field)
{
  lv_obj_t *row = lv_obj_get_parent(value);
  lv_obj_t *key = lv_obj_get_child(row, 0);

  lv_obj_set_width(value, VALUE_WIDTH - EDIT_WIDTH - UI_SPACE_3);
  lv_obj_align(key, LV_ALIGN_LEFT_MID, 0, 0);
  lv_obj_align(value, LV_ALIGN_LEFT_MID, KEY_WIDTH, 0);

  lv_obj_t *edit = ui_button_create(row, "Edit", false);
  lv_obj_set_width(edit, EDIT_WIDTH);
  lv_obj_align(edit, LV_ALIGN_RIGHT_MID, 0, 0);
  lv_obj_add_event_cb(edit, edit_clicked_cb,
      LV_EVENT_CLICKED, (void *)(uintptr_t)field);
}

/* A wide button below a page's rows */
static lv_obj_t *create_action(lv_obj_t *page, const char *text,
    lv_event_cb_t clicked)
{
  /* A transparent holder, to space the button from the rows */
  lv_obj_t *action = lv_obj_create(page);
  lv_obj_remove_style_all(action);
  lv_obj_set_size(action, CONTENT_WIDTH, UI_TOUCH_MIN + UI_SPACE_4);
  lv_obj_clear_flag(action, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *button = ui_button_create(action, text, false);
  lv_obj_set_width(button, ACTION_WIDTH);
  lv_obj_align(button, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

  return button;
}

/* Secondary text explaining the control above it */
static lv_obj_t *create_note(lv_obj_t *page, const char *text)
{
  lv_obj_t *note = ui_label_create(
      page, UI_FONT_CAPTION, UI_COLOR_SECONDARY, text);

  lv_obj_set_width(note, CONTENT_WIDTH);
  lv_label_set_long_mode(note, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_top(note, UI_SPACE_4, 0);

  return note;
}

/* Needs no network, so that a bad configuration can be undone */
static void create_device_controls(lv_obj_t *page)
{
  create_action(page, "Restart controller", restart_clicked_cb);
  create_note(page, "Saved settings are kept.");

  lv_obj_t *reset = create_action(
      page, "Factory reset", factory_reset_clicked_cb);
  ui_button_set_destructive(reset);
  /* Well apart from Restart, to avoid a mistaken tap */
  lv_obj_set_height(lv_obj_get_parent(reset),
      UI_TOUCH_MIN + UI_SPACE_12);
  create_note(page, "Returns every setting to its default.");
}

/* One button matrix, to save the internal RAM of a button each */
static void create_sleep_controls(lv_obj_t *page)
{
  /* A transparent holder, to space the buttons from the row */
  lv_obj_t *holder = lv_obj_create(page);
  lv_obj_remove_style_all(holder);
  lv_obj_set_size(holder, CONTENT_WIDTH, UI_TOUCH_MIN + UI_SPACE_4);
  lv_obj_clear_flag(holder, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *choices = lv_btnmatrix_create(holder);
  sleep_choices = choices;
  lv_obj_remove_style_all(choices);
  lv_btnmatrix_set_map(choices, (const char **)sleep_labels);
  lv_btnmatrix_set_btn_ctrl_all(choices, LV_BTNMATRIX_CTRL_CHECKABLE |
      LV_BTNMATRIX_CTRL_CLICK_TRIG | LV_BTNMATRIX_CTRL_NO_REPEAT);
  lv_btnmatrix_set_one_checked(choices, true);
  lv_obj_set_size(choices, CONTENT_WIDTH, UI_TOUCH_MIN);
  lv_obj_align(choices, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_set_style_pad_column(choices, UI_SPACE_2, 0);

  lv_obj_set_style_radius(choices, UI_RADIUS_SMALL, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(choices, UI_COLOR_SURFACE, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(choices, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_border_color(choices,
      UI_COLOR_BORDER, LV_PART_ITEMS);
  lv_obj_set_style_border_width(choices,
      UI_BORDER_WIDTH, LV_PART_ITEMS);
  lv_obj_set_style_text_font(choices, UI_FONT_STATION, LV_PART_ITEMS);
  lv_obj_set_style_text_color(choices,
      UI_COLOR_PRIMARY, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(choices,
      UI_COLOR_SELECTED, LV_PART_ITEMS | LV_STATE_PRESSED);
  lv_obj_set_style_bg_color(choices,
      UI_COLOR_PRIMARY, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_text_color(choices,
      UI_COLOR_CANVAS, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_add_event_cb(choices,
      sleep_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

  sleep_note = create_note(page, sleep_hint);
}

static void create_content(void)
{
  lv_obj_t *panel = ui_panel_create(settings_screen);

  heading = ui_heading_create(panel, "");
  lv_obj_align(heading, LV_ALIGN_TOP_LEFT, CONTENT_MARGIN, 28);

  read_only = ui_label_create(
      panel, UI_FONT_SECTION, UI_COLOR_SECONDARY, "Read only");
  lv_obj_align(read_only, LV_ALIGN_TOP_RIGHT, -CONTENT_MARGIN, 28);

  for (int i = 0; i < CATEGORY_COUNT; i++) {
    pages[i] = create_page(panel);
  }

  for (int i = 0; i < ROW_COUNT; i++) {
    values[i] = create_row(pages[rows[i].category], rows[i].key);
  }

  make_editable(values[ROW_SERVER_URL], UI_CONFIG_AZURACAST_URL);
  make_editable(values[ROW_LMS_URL], UI_CONFIG_LMS_URL);

  create_action(pages[CATEGORY_NETWORK], "Change network",
      change_network_clicked_cb);
  create_action(pages[CATEGORY_PLAYER], "Select player",
      select_player_clicked_cb);

  create_sleep_controls(pages[CATEGORY_DISPLAY]);
  ui_update_create_section(pages[CATEGORY_DEVICE], values[ROW_UPDATE],
      settings_screen);
  create_device_controls(pages[CATEGORY_DEVICE]);
}

/* Fill in the values that only change across a reboot */
static void show_configuration(void)
{
  /* Static to spare the LVGL task's stack */
  static settings_t settings;

  if (settings_get(&settings) == ESP_OK) {
    set_value(ROW_SSID, settings.wifi_ssid);
    set_value(ROW_SERVER_URL, settings.azuracast_url);
    set_value(ROW_LMS_URL, settings.lms_url);
  }

  /* The copy holds the Wi-Fi password, which is never displayed */
  memset(&settings, 0, sizeof(settings));

  set_value(ROW_BRIGHTNESS, "Not adjustable: on or off only");
  show_sleep_timeout(display_sleep_timeout());
  set_value(ROW_INSTALLED, esp_app_get_description()->version);
  set_value(ROW_FIRMWARE, esp_app_get_description()->version);
  set_value(ROW_IDF, esp_get_idf_version());
}

void ui_settings_create(lv_obj_t *return_screen)
{
  return_to = return_screen;

  settings_screen = lv_obj_create(NULL);
  ui_style_screen(settings_screen);

  create_sidebar();
  create_content();
  show_configuration();
  select_category(CATEGORY_NETWORK);

  lv_timer_create(refresh_timer_cb, REFRESH_MS, NULL);
}

void ui_settings_show(void)
{
  refresh();
  lv_scr_load(settings_screen);
}

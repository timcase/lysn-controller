#include "ui_wifi_picker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

#include "settings.h"
#include "ui_components.h"
#include "ui_config_editor.h"
#include "ui_text_entry.h"
#include "ui_theme.h"
#include "wifi.h"

#define REFRESH_MS 250
#define MARGIN 28
#define BUTTON_TOP 12
#define CANCEL_WIDTH 120
#define REFRESH_WIDTH 120
#define HIDDEN_WIDTH 190
#define MESSAGE_TOP 72
#define LIST_TOP 100
#define ROW_WIDTH (UI_SCREEN_WIDTH - 2 * MARGIN)
#define ROW_HEIGHT 56
#define STATUS_WIDTH 136
#define TEXT_WIDTH (ROW_WIDTH - STATUS_WIDTH - 3 * UI_SPACE_4)
#define SSID_MAX_LENGTH (SETTINGS_WIFI_SSID_SIZE - 1)
#define PASSWORD_MAX_LENGTH (SETTINGS_WIFI_PASSWORD_SIZE - 1)

/* Too big for internal RAM, so allocated in PSRAM while open */
typedef struct {
  network_scan_t scan;
  char configured[SETTINGS_WIFI_SSID_SIZE];
  /* The network being joined, for the editor */
  char ssid[SETTINGS_WIFI_SSID_SIZE];
  network_security_t security;
  bool hidden;
  char hint[128];
} model_t;

/* Only one picker can be open; screen is NULL when none is */
static struct {
  lv_obj_t *screen;
  lv_obj_t *return_to;
  lv_obj_t *message;
  lv_obj_t *list;
  lv_obj_t *refresh;
  lv_timer_t *timer;
  model_t *model;
  bool drawn;                  /* revision is valid */
  uint32_t revision;
} picker;

/* Shared by every row, to save internal RAM */
static lv_style_t row_style;
static lv_style_t pressed_style;
static lv_style_t disabled_style;
static lv_style_t name_style;
static lv_style_t detail_style;
static lv_style_t status_style;

static void text_style(lv_style_t *style, const lv_font_t *font,
    lv_color_t color)
{
  lv_style_init(style);
  lv_style_set_text_font(style, font);
  lv_style_set_text_color(style, color);
}

static void init_styles(void)
{
  static bool done;

  if (done) {
    return;
  }

  lv_style_init(&row_style);
  lv_style_set_radius(&row_style, UI_RADIUS_SMALL);
  lv_style_set_bg_color(&row_style, UI_COLOR_SURFACE);
  lv_style_set_bg_opa(&row_style, LV_OPA_COVER);

  lv_style_init(&pressed_style);
  lv_style_set_bg_color(&pressed_style, UI_COLOR_SELECTED);

  lv_style_init(&disabled_style);
  lv_style_set_opa(&disabled_style, LV_OPA_40);

  text_style(&name_style, UI_FONT_STATION, UI_COLOR_PRIMARY);
  text_style(&detail_style, UI_FONT_CAPTION, UI_COLOR_SECONDARY);
  text_style(&status_style, UI_FONT_BODY, UI_COLOR_SECONDARY);
  lv_style_set_text_align(&status_style, LV_TEXT_ALIGN_RIGHT);

  done = true;
}

static bool submit(const char *ssid, const char *password,
    char *message, size_t size, void *context)
{
  model_t *model = picker.model;
  const char *name = model->hidden ? ssid : model->ssid;

  if (model->security == NETWORK_PERSONAL && !model->hidden &&
      (password == NULL || password[0] == '\0')) {
    snprintf(message, size, "Enter the password.");
    return false;
  }

  return ui_config_save_wifi(name,
      password != NULL ? password : "", message, size);
}

/* Ask for what joining the network in the model needs */
static void open_editor(void)
{
  model_t *model = picker.model;
  bool open = !model->hidden && model->security == NETWORK_OPEN;
  ui_text_entry_config_t config = {
    .title = model->hidden ? "HIDDEN NETWORK" : "JOIN NETWORK",
    .hint = model->hint,
    .submit_label = "Save and restart",
    .password = !open,
    .password_max_length = PASSWORD_MAX_LENGTH,
    .full_keyboard = true,
    .submit = submit,
  };

  if (model->hidden) {
    config.text = "";
    config.placeholder = "Network name";
    config.max_length = SSID_MAX_LENGTH;
    strlcpy(model->hint, "Names are case sensitive. Leave the "
        "password empty for an open network.", sizeof(model->hint));
  } else if (open) {
    snprintf(model->hint, sizeof(model->hint), "\"%s\" is an open "
        "network: traffic on it is not encrypted.", model->ssid);
  } else {
    snprintf(model->hint, sizeof(model->hint),
        "Password for \"%s\"", model->ssid);
  }

  ui_text_entry_open(&config, picker.screen);
}

static void row_clicked_cb(lv_event_t *event)
{
  size_t i = (size_t)(uintptr_t)lv_event_get_user_data(event);
  const network_t *network = &picker.model->scan.networks[i];

  strlcpy(picker.model->ssid, network->ssid,
      sizeof(picker.model->ssid));
  picker.model->security = network->security;
  picker.model->hidden = false;
  open_editor();
}

/* A one line label that ends in dots if it doesn't fit */
static lv_obj_t *row_label(lv_obj_t *row, lv_style_t *style,
    lv_coord_t width, const char *text)
{
  lv_obj_t *label = lv_label_create(row);

  lv_obj_add_style(label, style, 0);
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_set_size(label, width,
      lv_font_get_line_height(
        lv_obj_get_style_text_font(label, LV_PART_MAIN)));
  lv_label_set_text(label, text);

  return label;
}

static void add_row(size_t i)
{
  const network_t *network = &picker.model->scan.networks[i];
  char signal[32];
  char detail[96];
  lv_obj_t *row = lv_btn_create(picker.list);

  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &row_style, 0);
  lv_obj_add_style(row, &pressed_style, LV_STATE_PRESSED);
  lv_obj_add_style(row, &disabled_style, LV_STATE_DISABLED);
  lv_obj_set_size(row, ROW_WIDTH, ROW_HEIGHT);

  if (network->security == NETWORK_UNSUPPORTED) {
    lv_obj_add_state(row, LV_STATE_DISABLED);
  } else {
    lv_obj_add_event_cb(row, row_clicked_cb,
        LV_EVENT_CLICKED, (void *)(uintptr_t)i);
  }

  ui_signal_text(signal, sizeof(signal), network->rssi);
  snprintf(detail, sizeof(detail), "%s%s  |  %s",
      strcmp(network->ssid, picker.model->configured) == 0
        ? "Saved  |  " : "",
      network->auth, signal);

  lv_obj_align(row_label(row, &name_style, TEXT_WIDTH, network->ssid),
      LV_ALIGN_TOP_LEFT, UI_SPACE_4, 3);
  lv_obj_align(row_label(row, &detail_style, TEXT_WIDTH, detail),
      LV_ALIGN_BOTTOM_LEFT, UI_SPACE_4, -2);
  lv_obj_align(row_label(row, &status_style, STATUS_WIDTH,
        network->connected ? "Connected" : ""),
      LV_ALIGN_RIGHT_MID, -UI_SPACE_3, 0);
}

static void draw_rows(void)
{
  lv_coord_t scroll = lv_obj_get_scroll_y(picker.list);

  lv_obj_clean(picker.list);

  for (size_t i = 0; i < picker.model->scan.count; i++) {
    add_row(i);
  }

  lv_obj_update_layout(picker.list);
  lv_obj_scroll_to_y(picker.list, scroll, LV_ANIM_OFF);
  /* The new list may be shorter than the old position */
  lv_obj_readjust_scroll(picker.list, LV_ANIM_OFF);
}

static void describe_scan(void)
{
  const network_scan_t *scan = &picker.model->scan;
  char text[128];

  if (scan->state == NETWORK_SCAN_RUNNING) {
    strlcpy(text, "Scanning for networks...", sizeof(text));
  } else if (scan->state == NETWORK_SCAN_FAILED) {
    strlcpy(text, "Scan failed. Tap Refresh to try again.",
        sizeof(text));
  } else if (scan->count == 0) {
    strlcpy(text, "No networks found. Only 2.4 GHz networks can be "
        "used.", sizeof(text));
  } else if (scan->truncated) {
    snprintf(text, sizeof(text), "Showing the %d strongest networks.",
        WIFI_MAX_NETWORKS);
  } else {
    snprintf(text, sizeof(text), "%u %s. A change applies after a "
        "restart.", (unsigned)scan->count,
        scan->count == 1 ? "network" : "networks");
  }

  if (strcmp(lv_label_get_text(picker.message), text) != 0) {
    lv_label_set_text(picker.message, text);
  }

  if (scan->state == NETWORK_SCAN_RUNNING) {
    lv_obj_add_state(picker.refresh, LV_STATE_DISABLED);
  } else {
    lv_obj_clear_state(picker.refresh, LV_STATE_DISABLED);
  }
}

/* Redraw only on new results, so that scrolling isn't disturbed */
static void update(void)
{
  network_scan_t *scan = &picker.model->scan;

  if (!wifi_scan_get(scan)) {
    return;
  }

  if (!picker.drawn || scan->revision != picker.revision) {
    picker.drawn = true;
    picker.revision = scan->revision;
    draw_rows();
  }

  describe_scan();
}

static void timer_cb(lv_timer_t *timer)
{
  update();
}

static void refresh_clicked_cb(lv_event_t *event)
{
  wifi_scan_request();
  update();
}

static void hidden_clicked_cb(lv_event_t *event)
{
  picker.model->security = NETWORK_PERSONAL;
  picker.model->hidden = true;
  open_editor();
}

static void cancel_clicked_cb(lv_event_t *event)
{
  lv_scr_load(picker.return_to);
  lv_timer_del(picker.timer);

  /* Deferred: this runs inside an event of one of its children */
  lv_obj_del_async(picker.screen);
  heap_caps_free(picker.model);
  picker.model = NULL;
  picker.screen = NULL;
}

static lv_obj_t *header_button(const char *text, lv_coord_t width,
    lv_coord_t right, lv_event_cb_t clicked)
{
  lv_obj_t *button = ui_button_create(picker.screen, text, false);

  lv_obj_set_width(button, width);
  lv_obj_align(button, LV_ALIGN_TOP_RIGHT, -right, BUTTON_TOP);
  lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

  return button;
}

static void create_list(void)
{
  lv_obj_t *list = lv_obj_create(picker.screen);
  picker.list = list;
  lv_obj_remove_style_all(list);
  lv_obj_set_size(list, UI_SCREEN_WIDTH, UI_SCREEN_HEIGHT - LIST_TOP);
  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, LIST_TOP);
  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);
  lv_obj_set_style_pad_hor(list, MARGIN, 0);
  lv_obj_set_style_pad_bottom(list, UI_SPACE_3, 0);
  lv_obj_set_style_pad_row(list, UI_SPACE_2, 0);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_style_bg_color(list,
      UI_COLOR_MUTED, LV_PART_SCROLLBAR);
  lv_obj_set_style_bg_opa(list, LV_OPA_COVER, LV_PART_SCROLLBAR);
  lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);
}

/* The network name in the saved settings */
static bool read_configured(char *out, size_t size)
{
  settings_t *settings = malloc(sizeof(*settings));
  bool read = settings != NULL && settings_get(settings) == ESP_OK;

  if (read) {
    strlcpy(out, settings->wifi_ssid, size);
  }

  if (settings != NULL) {
    /* The copy holds the Wi-Fi password too */
    memset(settings, 0, sizeof(*settings));
    free(settings);
  }

  return read;
}

void ui_wifi_picker_open(lv_obj_t *return_screen)
{
  if (picker.screen != NULL) {
    return;
  }

  model_t *model =
    heap_caps_calloc(1, sizeof(*model), MALLOC_CAP_SPIRAM);

  if (model == NULL ||
      !read_configured(model->configured, sizeof(model->configured))) {
    heap_caps_free(model);
    return;
  }

  init_styles();

  picker.model = model;
  picker.return_to = return_screen;
  picker.drawn = false;
  picker.screen = lv_obj_create(NULL);
  ui_style_screen(picker.screen);

  lv_obj_t *title = ui_heading_create(picker.screen, "SELECT NETWORK");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, MARGIN, MARGIN);

  header_button("Cancel", CANCEL_WIDTH, MARGIN, cancel_clicked_cb);
  picker.refresh = header_button("Refresh", REFRESH_WIDTH,
      MARGIN + CANCEL_WIDTH + UI_SPACE_3, refresh_clicked_cb);
  header_button("Hidden network", HIDDEN_WIDTH,
      MARGIN + CANCEL_WIDTH + REFRESH_WIDTH + 2 * UI_SPACE_3,
      hidden_clicked_cb);

  picker.message = ui_label_create(picker.screen,
      UI_FONT_CAPTION, UI_COLOR_SECONDARY, "");
  lv_obj_align(picker.message,
      LV_ALIGN_TOP_LEFT, MARGIN, MESSAGE_TOP);

  create_list();

  wifi_scan_request();
  update();
  picker.timer = lv_timer_create(timer_cb, REFRESH_MS, NULL);
  lv_scr_load(picker.screen);
}

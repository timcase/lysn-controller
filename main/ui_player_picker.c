#include "ui_player_picker.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_heap_caps.h"

#include "lms.h"
#include "settings.h"
#include "ui_components.h"
#include "ui_config_editor.h"
#include "ui_theme.h"
#include "wifi.h"

#define REFRESH_MS 250
#define MARGIN 28
#define BUTTON_TOP 12
#define REFRESH_WIDTH 120
#define CANCEL_WIDTH 120
#define SAVE_WIDTH 208
#define MESSAGE_TOP 72
#define LIST_TOP 100
#define ROW_WIDTH (UI_SCREEN_WIDTH - 2 * MARGIN)
#define ROW_HEIGHT 56
#define STATUS_WIDTH 136
#define TEXT_WIDTH (ROW_WIDTH - STATUS_WIDTH - 3 * UI_SPACE_4)
#define MESSAGE_SIZE 128

/* Automatic, every player, and two IDs that LMS didn't report */
#define MAX_ROWS (LMS_MAX_PLAYERS + 3)

/* Too big for internal RAM, so allocated in PSRAM while open */
typedef struct {
  lms_catalog_t catalog;
  char configured[SETTINGS_LMS_PLAYER_ID_SIZE];  /* "" = automatic */
  char selected[SETTINGS_LMS_PLAYER_ID_SIZE];
  char ids[MAX_ROWS][SETTINGS_LMS_PLAYER_ID_SIZE];
} model_t;

/* Only one picker can be open; screen is NULL when none is */
static struct {
  lv_obj_t *screen;
  lv_obj_t *return_to;
  lv_obj_t *message;
  lv_obj_t *list;
  lv_obj_t *refresh;
  lv_obj_t *cancel;
  lv_obj_t *save;
  lv_timer_t *timer;
  model_t *model;
  size_t rows;
  bool drawn;                  /* the two fields below are valid */
  lms_catalog_state_t state;
  uint32_t revision;
  bool saved;                  /* waiting for the restart */
  bool failed;                 /* a save error is being shown */
} picker;

/* Shared by every row, to save internal RAM */
static lv_style_t row_style;
static lv_style_t pressed_style;
static lv_style_t checked_style;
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
  /*
   * LVGL insets the content by the border width on every side, so keep
   * the selection border on all rows and only show it when selected.
   */
  lv_style_set_border_width(&row_style, 4);
  lv_style_set_border_side(&row_style, LV_BORDER_SIDE_LEFT);
  lv_style_set_border_opa(&row_style, LV_OPA_TRANSP);

  lv_style_init(&pressed_style);
  lv_style_set_bg_color(&pressed_style, UI_COLOR_SELECTED);

  lv_style_init(&checked_style);
  lv_style_set_bg_color(&checked_style, UI_COLOR_SELECTED);
  lv_style_set_border_color(&checked_style, UI_COLOR_PRIMARY);
  lv_style_set_border_opa(&checked_style, LV_OPA_COVER);

  text_style(&name_style, UI_FONT_STATION, UI_COLOR_PRIMARY);
  text_style(&detail_style, UI_FONT_CAPTION, UI_COLOR_SECONDARY);
  text_style(&status_style, UI_FONT_BODY, UI_COLOR_SECONDARY);
  lv_style_set_text_align(&status_style, LV_TEXT_ALIGN_RIGHT);

  done = true;
}

static void show_message(const char *text)
{
  if (strcmp(lv_label_get_text(picker.message), text) != 0) {
    lv_label_set_text(picker.message, text);
  }
}

static void check_selected_row(void)
{
  for (size_t i = 0; i < picker.rows; i++) {
    lv_obj_t *row = lv_obj_get_child(picker.list, i);

    if (strcmp(picker.model->ids[i], picker.model->selected) == 0) {
      lv_obj_add_state(row, LV_STATE_CHECKED);
    } else {
      lv_obj_clear_state(row, LV_STATE_CHECKED);
    }
  }
}

static void describe_catalog(void);

static void row_clicked_cb(lv_event_t *event)
{
  if (picker.saved) {
    return;
  }

  size_t i = (size_t)(uintptr_t)lv_event_get_user_data(event);

  strlcpy(picker.model->selected, picker.model->ids[i],
      sizeof(picker.model->selected));
  check_selected_row();
  picker.failed = false;
  describe_catalog();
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

static void add_row(const char *id, const char *name,
    const char *detail, const char *status)
{
  size_t i = picker.rows++;
  lv_obj_t *row = lv_btn_create(picker.list);

  lv_obj_remove_style_all(row);
  lv_obj_add_style(row, &row_style, 0);
  lv_obj_add_style(row, &pressed_style, LV_STATE_PRESSED);
  lv_obj_add_style(row, &checked_style, LV_STATE_CHECKED);
  lv_obj_set_size(row, ROW_WIDTH, ROW_HEIGHT);
  lv_obj_add_event_cb(row, row_clicked_cb,
      LV_EVENT_CLICKED, (void *)(uintptr_t)i);

  strlcpy(picker.model->ids[i], id, sizeof(picker.model->ids[i]));

  lv_obj_align(row_label(row, &name_style, TEXT_WIDTH, name),
      LV_ALIGN_TOP_LEFT, UI_SPACE_3, 3);
  lv_obj_align(row_label(row, &detail_style, TEXT_WIDTH, detail),
      LV_ALIGN_BOTTOM_LEFT, UI_SPACE_3, -2);
  lv_obj_align(row_label(row, &status_style, STATUS_WIDTH, status),
      LV_ALIGN_RIGHT_MID, -UI_SPACE_3, 0);
}

static const lms_player_t *find_player(const char *id)
{
  const lms_catalog_t *catalog = &picker.model->catalog;

  for (size_t i = 0; i < catalog->count; i++) {
    if (strcmp(catalog->players[i].id, id) == 0) {
      return &catalog->players[i];
    }
  }

  return NULL;
}

/* "Current setting" and "In use now", then the ID */
static void describe(char *out, size_t size, const char *id)
{
  const char *in_use = lms_player_id();
  const char *mark = "";

  if (strcmp(id, picker.model->configured) == 0) {
    mark = "Current setting  |  ";
  } else if (picker.model->configured[0] == '\0' && in_use != NULL &&
      strcmp(id, in_use) == 0) {
    mark = "In use now  |  ";
  }

  snprintf(out, size, "%s%s", mark, id);
}

static void add_player_row(const lms_player_t *player)
{
  char detail[96];

  describe(detail, sizeof(detail), player->id);
  add_row(player->id,
      player->name[0] != '\0' ? player->name : "Unnamed player",
      detail, player->connected ? "Connected" : "Disconnected");
}

/* Keep a configured or selected ID visible when LMS doesn't list it */
static void add_missing_row(const char *id)
{
  if (id[0] == '\0' || find_player(id) != NULL) {
    return;
  }

  lms_catalog_state_t state = picker.model->catalog.state;
  char detail[96];

  describe(detail, sizeof(detail), id);
  add_row(id, "Saved player", detail,
      state == LMS_CATALOG_READY ? "Not found"
      : state == LMS_CATALOG_LOADING ? "Checking..." : "Unknown");
}

static void draw_rows(void)
{
  const lms_catalog_t *catalog = &picker.model->catalog;
  lv_coord_t scroll = lv_obj_get_scroll_y(picker.list);

  lv_obj_clean(picker.list);
  picker.rows = 0;

  add_row("", "Automatic", picker.model->configured[0] == '\0'
      ? "Current setting  |  First player LMS reports"
      : "First player LMS reports", "");

  add_missing_row(picker.model->configured);

  if (strcmp(picker.model->selected, picker.model->configured) != 0) {
    add_missing_row(picker.model->selected);
  }

  for (size_t i = 0; i < catalog->count; i++) {
    add_player_row(&catalog->players[i]);
  }

  check_selected_row();

  lv_obj_update_layout(picker.list);
  lv_obj_scroll_to_y(picker.list, scroll, LV_ANIM_OFF);
  /* The new list may be shorter than the old position */
  lv_obj_readjust_scroll(picker.list, LV_ANIM_OFF);
}

static void describe_catalog(void)
{
  const lms_catalog_t *catalog = &picker.model->catalog;
  char text[MESSAGE_SIZE];

  if (!wifi_is_connected()) {
    strlcpy(text, "Unavailable: no Wi-Fi connection.", sizeof(text));
  } else if (catalog->state == LMS_CATALOG_LOADING) {
    strlcpy(text, "Looking for players...", sizeof(text));
  } else if (catalog->state == LMS_CATALOG_UNAVAILABLE) {
    strlcpy(text, "LMS unavailable. Check the server, then tap "
        "Refresh.", sizeof(text));
  } else if (catalog->count == 0) {
    strlcpy(text, "LMS reports no players.", sizeof(text));
  } else if (catalog->truncated) {
    snprintf(text, sizeof(text), "Showing only the first %d players "
        "that LMS reports.", LMS_MAX_PLAYERS);
  } else {
    snprintf(text, sizeof(text), "%u %s. A change applies after a "
        "restart.", (unsigned)catalog->count,
        catalog->count == 1 ? "player" : "players");
  }

  /* A save error stays until the next selection or refresh */
  if (!picker.failed) {
    show_message(text);
  }

  if (catalog->state == LMS_CATALOG_LOADING) {
    lv_obj_add_state(picker.refresh, LV_STATE_DISABLED);
  } else {
    lv_obj_clear_state(picker.refresh, LV_STATE_DISABLED);
  }
}

/* Redraw only on a change, so that scrolling isn't disturbed */
static void update(void)
{
  lms_catalog_t *catalog = &picker.model->catalog;

  if (picker.saved) {
    return;
  }

  if (!lms_catalog_get(catalog)) {
    if (picker.drawn) {
      return;
    }

    memset(catalog, 0, sizeof(*catalog));
    catalog->state = LMS_CATALOG_UNAVAILABLE;
  }

  if (!picker.drawn || catalog->state != picker.state ||
      catalog->revision != picker.revision) {
    picker.drawn = true;
    picker.state = catalog->state;
    picker.revision = catalog->revision;
    draw_rows();
  }

  describe_catalog();
}

static void timer_cb(lv_timer_t *timer)
{
  update();
}

static void refresh_clicked_cb(lv_event_t *event)
{
  picker.failed = false;
  lms_catalog_refresh();
  update();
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

static void lock(lv_obj_t *obj)
{
  lv_obj_add_state(obj, LV_STATE_DISABLED);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
}

static void save_clicked_cb(lv_event_t *event)
{
  char message[MESSAGE_SIZE] = "";
  bool saved = ui_config_save(UI_CONFIG_LMS_PLAYER,
      picker.model->selected, message, sizeof(message));

  show_message(message);
  picker.failed = !saved;

  if (saved) {
    picker.saved = true;
    lock(picker.refresh);
    lock(picker.cancel);
    lock(picker.save);
  }
}

static lv_obj_t *header_button(const char *text, bool primary,
    lv_coord_t width, lv_coord_t right, lv_event_cb_t clicked)
{
  lv_obj_t *button = ui_button_create(picker.screen, text, primary);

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

/* The player ID in the saved settings */
static bool read_configured(char *out, size_t size)
{
  settings_t *settings = malloc(sizeof(*settings));
  bool read = settings != NULL && settings_get(settings) == ESP_OK;

  if (read) {
    strlcpy(out, settings->lms_player_id, size);
  }

  if (settings != NULL) {
    /* The copy holds the Wi-Fi password too */
    memset(settings, 0, sizeof(*settings));
    free(settings);
  }

  return read;
}

void ui_player_picker_open(lv_obj_t *return_screen)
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

  strlcpy(model->selected, model->configured, sizeof(model->selected));
  init_styles();

  picker.model = model;
  picker.return_to = return_screen;
  picker.rows = 0;
  picker.drawn = false;
  picker.saved = false;
  picker.failed = false;
  picker.screen = lv_obj_create(NULL);
  ui_style_screen(picker.screen);

  lv_obj_t *title = ui_heading_create(picker.screen, "SELECT PLAYER");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, MARGIN, MARGIN);

  picker.save = header_button("Save and restart", true,
      SAVE_WIDTH, MARGIN, save_clicked_cb);
  picker.cancel = header_button("Cancel", false, CANCEL_WIDTH,
      MARGIN + SAVE_WIDTH + UI_SPACE_3, cancel_clicked_cb);
  picker.refresh = header_button("Refresh", false, REFRESH_WIDTH,
      MARGIN + SAVE_WIDTH + CANCEL_WIDTH + 2 * UI_SPACE_3,
      refresh_clicked_cb);

  picker.message = ui_label_create(picker.screen,
      UI_FONT_CAPTION, UI_COLOR_SECONDARY, "");
  lv_obj_align(picker.message,
      LV_ALIGN_TOP_LEFT, MARGIN, MESSAGE_TOP);

  create_list();

  lms_catalog_refresh();
  update();
  picker.timer = lv_timer_create(timer_cb, REFRESH_MS, NULL);
  lv_scr_load(picker.screen);
}

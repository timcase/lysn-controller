#include "ui_text_entry.h"

#include <string.h>

#include "ui_components.h"
#include "ui_theme.h"

#define MARGIN 28
#define BUTTON_TOP 12
#define CANCEL_WIDTH 120
#define SUBMIT_WIDTH 208
#define FIELD_TOP 72
#define MESSAGE_TOP 136
#define KEYBOARD_HEIGHT 300
#define SHOW_WIDTH 96
#define TEXT_WIDTH 340      /* when there is also a password */
/* Marks the field that the keyboard types into */
#define STATE_ACTIVE LV_STATE_USER_1
#define MESSAGE_SIZE 128

/*
 * Key widths, relative to the others in the same row. Mode keys act on
 * release: acting on press would press whatever key the new layout puts
 * under the finger, switching straight back.
 */
#define KEY(width) ((lv_btnmatrix_ctrl_t)(width))
#define MODE_KEY(width)                                   \
  (LV_BTNMATRIX_CTRL_CHECKED |                            \
   LV_BTNMATRIX_CTRL_NO_REPEAT |                          \
   LV_BTNMATRIX_CTRL_CLICK_TRIG | (width))
#define EDIT_KEY(width) (LV_BTNMATRIX_CTRL_CHECKED | (width))

#define BOTTOM_ROW(mode)                                  \
  LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT,                        \
  ":", "/", ".", "-", "_", mode, ""
#define BOTTOM_CTRL                                       \
  EDIT_KEY(2), EDIT_KEY(2),                               \
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), MODE_KEY(3)

/*
 * The keys cover what settings_validate() accepts in a URL. The labels
 * "ABC", "abc", "1#" and the symbols are interpreted by LVGL's keyboard.
 * The mode key is last so that the performance monitor in the bottom
 * right corner doesn't hide a character.
 */
static const char *const lower_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
  "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
  "ABC", "z", "x", "c", "v", "b", "n", "m", "\n",
  BOTTOM_ROW("1#")
};

static const char *const upper_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
  "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
  "abc", "Z", "X", "C", "V", "B", "N", "M", "\n",
  BOTTOM_ROW("1#")
};

static const lv_btnmatrix_ctrl_t letter_ctrl[] = {
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), EDIT_KEY(3),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1),
  MODE_KEY(3), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2),
  BOTTOM_CTRL
};

static const char *const symbol_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "[", "]", "(", ")", "{", "}", "<", ">", "\n",
  "~", "%", "&", "=", "+", "$", "!", "*", "\n",
  "'", ",", ";", "^", "`", "|", "\n",
  BOTTOM_ROW("abc")
};

static const lv_btnmatrix_ctrl_t symbol_ctrl[] = {
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), EDIT_KEY(3),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  BOTTOM_CTRL
};

/*
 * The full keyboard has every printable ASCII character, for SSIDs and
 * passwords. The blank wide key is the space bar.
 */
#define FULL_BOTTOM_ROW(mode)                             \
  LV_SYMBOL_LEFT, LV_SYMBOL_RIGHT,                        \
  "@", " ", ".", "-", "_", mode, ""
#define FULL_BOTTOM_CTRL                                  \
  EDIT_KEY(2), EDIT_KEY(2),                               \
  KEY(2), KEY(6), KEY(2), KEY(2), KEY(2), MODE_KEY(3)

static const char *const full_lower_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "\n",
  "a", "s", "d", "f", "g", "h", "j", "k", "l", "\n",
  "ABC", "z", "x", "c", "v", "b", "n", "m", "\n",
  FULL_BOTTOM_ROW("1#")
};

static const char *const full_upper_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P", "\n",
  "A", "S", "D", "F", "G", "H", "J", "K", "L", "\n",
  "abc", "Z", "X", "C", "V", "B", "N", "M", "\n",
  FULL_BOTTOM_ROW("1#")
};

static const lv_btnmatrix_ctrl_t full_letter_ctrl[] = {
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), EDIT_KEY(3),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1),
  MODE_KEY(3), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2),
  FULL_BOTTOM_CTRL
};

static const char *const full_symbol_map[] = {
  "1", "2", "3", "4", "5", "6", "7", "8", "9", "0",
  LV_SYMBOL_BACKSPACE, "\n",
  "!", "#", "$", "%", "&", "*", "+", "=", "?", "^", "\n",
  "(", ")", "[", "]", "{", "}", "<", ">", "~", "\n",
  "'", "\"", "`", ",", ";", ":", "/", "\\", "|", "\n",
  FULL_BOTTOM_ROW("abc")
};

static const lv_btnmatrix_ctrl_t full_symbol_ctrl[] = {
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2),
  KEY(2), KEY(2), KEY(2), KEY(2), KEY(2), EDIT_KEY(3),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1), KEY(1),
  KEY(1), KEY(1), KEY(1), KEY(1),
  FULL_BOTTOM_CTRL
};

/* The maps stay in flash; LVGL only reads them despite its types */
static void set_map(lv_obj_t *keyboard, lv_keyboard_mode_t mode,
    const char *const map[], const lv_btnmatrix_ctrl_t ctrl[])
{
  lv_keyboard_set_map(keyboard, mode, (const char **)map, ctrl);
}

/* Only one editor can be open; editor is NULL when none is */
static struct {
  lv_obj_t *editor;
  lv_obj_t *return_to;
  lv_obj_t *field;          /* NULL without a text field */
  lv_obj_t *password;       /* NULL without a password field */
  lv_obj_t *show;
  lv_obj_t *message;
  lv_obj_t *cancel;
  lv_obj_t *submit;
  lv_obj_t *keyboard;
  ui_text_entry_config_t config;
} entry;

/* Inter has no symbol glyphs, so borrow them from the icon font */
static const lv_font_t *key_font(void)
{
  static lv_font_t font;

  font = *UI_FONT_STATION;
  font.fallback = UI_FONT_ICON;

  return &font;
}

static void show_message(const char *text, lv_color_t color)
{
  lv_label_set_text(entry.message, text);
  lv_obj_set_style_text_color(entry.message, color, 0);
}

static void lock(lv_obj_t *obj)
{
  lv_obj_add_state(obj, LV_STATE_DISABLED);
  lv_obj_clear_flag(obj, LV_OBJ_FLAG_CLICKABLE);
}

/*
 * LVGL frees its text without clearing it, so clear the password first.
 * Earlier buffers, outgrown while typing, can't be reached.
 */
static void wipe_password(void)
{
  if (entry.password == NULL) {
    return;
  }

  char *text = (char *)lv_textarea_get_text(entry.password);
  char *shown = lv_label_get_text(
      lv_textarea_get_label(entry.password));

  memset(text, 0, strlen(text));
  memset(shown, 0, strlen(shown));
}

static void cancel_clicked_cb(lv_event_t *event)
{
  lv_scr_load(entry.return_to);
  wipe_password();

  /* Deferred: this runs inside an event of one of its children */
  lv_obj_del_async(entry.editor);
  entry.editor = NULL;
}

static void submit_clicked_cb(lv_event_t *event)
{
  char message[MESSAGE_SIZE] = "";
  bool accepted = entry.config.submit(
      entry.field != NULL ? lv_textarea_get_text(entry.field) : "",
      entry.password != NULL
        ? lv_textarea_get_text(entry.password) : NULL,
      message, sizeof(message), entry.config.context);

  show_message(message, UI_COLOR_PRIMARY);

  if (accepted) {
    lv_obj_t *const inputs[] = {
      entry.field, entry.password, entry.show, entry.keyboard,
      entry.cancel, entry.submit,
    };

    for (size_t i = 0; i < sizeof(inputs) / sizeof(inputs[0]); i++) {
      if (inputs[i] != NULL) {
        lock(inputs[i]);
      }
    }
  }
}

/* An error no longer applies once the text changes */
static void field_changed_cb(lv_event_t *event)
{
  show_message(entry.config.hint, UI_COLOR_SECONDARY);
}

static void activate(lv_obj_t *field)
{
  if (entry.field != NULL) {
    lv_obj_clear_state(entry.field, STATE_ACTIVE);
  }
  if (entry.password != NULL) {
    lv_obj_clear_state(entry.password, STATE_ACTIVE);
  }

  lv_obj_add_state(field, STATE_ACTIVE);
  lv_keyboard_set_textarea(entry.keyboard, field);
}

static void field_pressed_cb(lv_event_t *event)
{
  activate(lv_event_get_target(event));
}

static lv_obj_t *create_field(lv_coord_t x, lv_coord_t width,
    uint32_t max_length)
{
  lv_obj_t *field = lv_textarea_create(entry.editor);
  lv_obj_remove_style_all(field);
  lv_textarea_set_one_line(field, true);
  lv_obj_set_width(field, width);
  lv_obj_align(field, LV_ALIGN_TOP_LEFT, x, FIELD_TOP);

  lv_obj_set_style_bg_color(field, UI_COLOR_SURFACE, 0);
  lv_obj_set_style_bg_opa(field, LV_OPA_COVER, 0);
  lv_obj_set_style_radius(field, UI_RADIUS_SMALL, 0);
  lv_obj_set_style_border_color(field, UI_COLOR_BORDER, 0);
  lv_obj_set_style_border_color(field, UI_COLOR_MUTED, STATE_ACTIVE);
  lv_obj_set_style_border_width(field, UI_BORDER_WIDTH, 0);
  lv_obj_set_style_pad_all(field, UI_SPACE_3, 0);
  lv_obj_set_style_text_font(field, UI_FONT_ARTIST, 0);
  lv_obj_set_style_text_color(field, UI_COLOR_PRIMARY, 0);
  lv_obj_set_style_text_color(field,
      UI_COLOR_MUTED, LV_PART_TEXTAREA_PLACEHOLDER);

  /* A steady cursor: blinking would redraw while nothing happens */
  lv_obj_set_style_border_color(field,
      UI_COLOR_PRIMARY, LV_PART_CURSOR | STATE_ACTIVE);
  lv_obj_set_style_border_width(field,
      2, LV_PART_CURSOR | STATE_ACTIVE);
  lv_obj_set_style_border_side(field,
      LV_BORDER_SIDE_LEFT, LV_PART_CURSOR | STATE_ACTIVE);
  lv_obj_set_style_anim_time(field, 0, LV_PART_CURSOR);

  lv_textarea_set_max_length(field, max_length);
  lv_obj_add_event_cb(field, field_pressed_cb, LV_EVENT_PRESSED, NULL);

  return field;
}

static void show_clicked_cb(lv_event_t *event)
{
  bool masked = lv_textarea_get_password_mode(entry.password);

  lv_textarea_set_password_mode(entry.password, !masked);
  lv_label_set_text(lv_obj_get_child(entry.show, 0),
      masked ? "Hide" : "Show");
}

static void create_fields(const ui_text_entry_config_t *config)
{
  lv_coord_t x = MARGIN;
  lv_coord_t width = UI_SCREEN_WIDTH - 2 * MARGIN;

  if (config->text != NULL) {
    lv_coord_t text_width = config->password ? TEXT_WIDTH : width;

    entry.field = create_field(x, text_width, config->max_length);
    lv_textarea_set_text(entry.field, config->text);

    if (config->placeholder != NULL) {
      lv_textarea_set_placeholder_text(entry.field,
          config->placeholder);
    }

    lv_obj_add_event_cb(entry.field,
        field_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);
    x += text_width + UI_SPACE_3;
    width -= text_width + UI_SPACE_3;
  }

  if (!config->password) {
    return;
  }

  entry.password = create_field(x,
      width - SHOW_WIDTH - UI_SPACE_3, config->password_max_length);
  lv_textarea_set_password_show_time(entry.password, 0);
  lv_textarea_set_password_mode(entry.password, true);
  lv_textarea_set_placeholder_text(entry.password, "Password");
  lv_obj_add_event_cb(entry.password,
      field_changed_cb, LV_EVENT_VALUE_CHANGED, NULL);

  entry.show = ui_button_create(entry.editor, "Show", false);
  lv_obj_set_width(entry.show, SHOW_WIDTH);
  lv_obj_align(entry.show, LV_ALIGN_TOP_RIGHT, -MARGIN, FIELD_TOP);
  lv_obj_add_event_cb(entry.show,
      show_clicked_cb, LV_EVENT_CLICKED, NULL);
}

static void create_keyboard(bool full)
{
  lv_obj_t *keyboard = lv_keyboard_create(entry.editor);
  entry.keyboard = keyboard;
  lv_obj_remove_style_all(keyboard);
  lv_obj_set_size(keyboard, UI_SCREEN_WIDTH, KEYBOARD_HEIGHT);
  /* Removing the styles also removed its default alignment */
  lv_obj_align(keyboard, LV_ALIGN_BOTTOM_MID, 0, 0);

  /*
   * The maps are shared by every keyboard, so set all of them. The
   * current mode's is set last so that it takes effect.
   */
  const lv_btnmatrix_ctrl_t *letters =
    full ? full_letter_ctrl : letter_ctrl;

  set_map(keyboard, LV_KEYBOARD_MODE_TEXT_UPPER,
      full ? full_upper_map : upper_map, letters);
  set_map(keyboard, LV_KEYBOARD_MODE_SPECIAL,
      full ? full_symbol_map : symbol_map,
      full ? full_symbol_ctrl : symbol_ctrl);
  set_map(keyboard, LV_KEYBOARD_MODE_TEXT_LOWER,
      full ? full_lower_map : lower_map, letters);

  lv_obj_set_style_pad_all(keyboard, UI_SPACE_2, 0);
  lv_obj_set_style_pad_gap(keyboard, UI_SPACE_1, 0);
  lv_obj_set_style_text_font(keyboard, key_font(), LV_PART_ITEMS);
  lv_obj_set_style_text_color(keyboard,
      UI_COLOR_PRIMARY, LV_PART_ITEMS);
  lv_obj_set_style_radius(keyboard, UI_RADIUS_SMALL, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keyboard,
      UI_COLOR_SURFACE, LV_PART_ITEMS);
  lv_obj_set_style_bg_opa(keyboard, LV_OPA_COVER, LV_PART_ITEMS);
  lv_obj_set_style_bg_color(keyboard,
      UI_COLOR_SELECTED, LV_PART_ITEMS | LV_STATE_CHECKED);
  lv_obj_set_style_bg_color(keyboard,
      UI_COLOR_MUTED, LV_PART_ITEMS | LV_STATE_PRESSED);
}

void ui_text_entry_open(const ui_text_entry_config_t *config,
    lv_obj_t *return_screen)
{
  if (entry.editor != NULL) {
    return;
  }

  entry.config = *config;
  entry.return_to = return_screen;
  entry.field = NULL;
  entry.password = NULL;
  entry.show = NULL;
  entry.keyboard = NULL;
  entry.editor = lv_obj_create(NULL);
  ui_style_screen(entry.editor);

  lv_obj_t *title = ui_heading_create(entry.editor, config->title);
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, MARGIN, MARGIN);

  entry.submit = ui_button_create(
      entry.editor, config->submit_label, true);
  if (config->destructive) {
    ui_button_set_destructive(entry.submit);
  }
  lv_obj_set_width(entry.submit, SUBMIT_WIDTH);
  lv_obj_align(entry.submit,
      LV_ALIGN_TOP_RIGHT, -MARGIN, BUTTON_TOP);
  lv_obj_add_event_cb(entry.submit,
      submit_clicked_cb, LV_EVENT_CLICKED, NULL);

  entry.cancel = ui_button_create(entry.editor, "Cancel", false);
  lv_obj_set_width(entry.cancel, CANCEL_WIDTH);
  lv_obj_align(entry.cancel, LV_ALIGN_TOP_RIGHT,
      -(MARGIN + SUBMIT_WIDTH + UI_SPACE_3), BUTTON_TOP);
  lv_obj_add_event_cb(entry.cancel,
      cancel_clicked_cb, LV_EVENT_CLICKED, NULL);

  entry.message = ui_label_create(entry.editor,
      UI_FONT_CAPTION, UI_COLOR_SECONDARY, config->hint);
  lv_obj_set_width(entry.message, UI_SCREEN_WIDTH - 2 * MARGIN);
  lv_label_set_long_mode(entry.message, LV_LABEL_LONG_WRAP);
  lv_obj_align(entry.message, LV_ALIGN_TOP_LEFT, MARGIN, MESSAGE_TOP);

  create_fields(config);

  lv_obj_t *first = entry.field != NULL ? entry.field : entry.password;

  if (first != NULL) {
    create_keyboard(config->full_keyboard);
    activate(first);
  }

  lv_scr_load(entry.editor);
}

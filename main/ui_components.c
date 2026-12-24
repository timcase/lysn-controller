#include "ui_components.h"
#include "ui_theme.h"

#include <stdio.h>

void ui_signal_text(char *out, size_t size, int rssi)
{
  const char *quality = rssi >= -60 ? "Good"
    : rssi >= -75 ? "Fair" : "Weak";

  snprintf(out, size, "%d dBm (%s)", rssi, quality);
}

void ui_style_screen(lv_obj_t *screen)
{
  lv_obj_set_style_bg_color(screen, UI_COLOR_CANVAS, 0);
  lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
  lv_obj_clear_flag(screen, LV_OBJ_FLAG_SCROLLABLE);
}

lv_obj_t *ui_label_create(
    lv_obj_t *parent,
    const lv_font_t *font,
    lv_color_t color,
    const char *text)
{
  lv_obj_t *label = lv_label_create(parent);

  lv_label_set_text(label, text);
  lv_obj_set_style_text_font(label, font, 0);
  lv_obj_set_style_text_color(label, color, 0);

  return label;
}

lv_obj_t *ui_heading_create(lv_obj_t *parent, const char *text)
{
  lv_obj_t *heading = ui_label_create(
      parent, UI_FONT_SECTION, UI_COLOR_SECONDARY, text);

  lv_obj_set_style_text_letter_space(heading, 2, 0);

  return heading;
}

lv_obj_t *ui_button_create(
    lv_obj_t *parent, const char *text, bool primary)
{
  lv_obj_t *button = lv_btn_create(parent);
  lv_obj_remove_style_all(button);
  lv_obj_set_height(button, UI_TOUCH_MIN);
  lv_obj_set_style_opa(button, LV_OPA_40, LV_STATE_DISABLED);
  lv_obj_set_style_radius(button, UI_RADIUS_SMALL, 0);
  lv_obj_set_style_bg_color(button,
      primary ? UI_COLOR_PRIMARY : UI_COLOR_SURFACE, 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);
  lv_obj_set_style_bg_color(button,
      primary ? UI_COLOR_SECONDARY : UI_COLOR_SELECTED,
      LV_STATE_PRESSED);

  if (!primary) {
    lv_obj_set_style_border_color(button, UI_COLOR_BORDER, 0);
    lv_obj_set_style_border_width(button, UI_BORDER_WIDTH, 0);
  }

  lv_obj_t *label = ui_label_create(button, UI_FONT_STATION,
      primary ? UI_COLOR_CANVAS : UI_COLOR_PRIMARY, text);
  lv_obj_center(label);

  return button;
}

void ui_button_set_destructive(lv_obj_t *button)
{
  lv_obj_set_style_bg_color(button, UI_COLOR_DANGER, 0);
  lv_obj_set_style_bg_color(button,
      UI_COLOR_DANGER_PRESSED, LV_STATE_PRESSED);
  lv_obj_set_style_border_width(button, 0, 0);
  lv_obj_set_style_text_color(lv_obj_get_child(button, 0),
      UI_COLOR_PRIMARY, 0);
}

lv_obj_t *ui_sidebar_create(lv_obj_t *screen)
{
  lv_obj_t *sidebar = lv_obj_create(screen);
  lv_obj_remove_style_all(sidebar);

  lv_obj_set_size(sidebar,
      UI_SIDEBAR_WIDTH,
      UI_SCREEN_HEIGHT);

  lv_obj_align(sidebar, LV_ALIGN_TOP_LEFT, 0, 0);
  lv_obj_set_style_bg_color(sidebar, UI_COLOR_SURFACE, 0);
  lv_obj_set_style_bg_opa(sidebar, LV_OPA_COVER, 0);
  lv_obj_clear_flag(sidebar, LV_OBJ_FLAG_SCROLLABLE);

  return sidebar;
}

lv_obj_t *ui_panel_create(lv_obj_t *screen)
{
  lv_obj_t *panel = lv_obj_create(screen);
  lv_obj_remove_style_all(panel);

  lv_obj_set_size(panel,
      UI_SCREEN_WIDTH - UI_SIDEBAR_WIDTH,
      UI_SCREEN_HEIGHT);

  lv_obj_align(panel, LV_ALIGN_TOP_RIGHT, 0, 0);
  lv_obj_clear_flag(panel, LV_OBJ_FLAG_SCROLLABLE);

  return panel;
}

lv_obj_t *ui_sidebar_list_create(lv_obj_t *sidebar)
{
  lv_obj_t *list = lv_obj_create(sidebar);
  lv_obj_remove_style_all(list);

  lv_obj_set_size(list,
      UI_SIDEBAR_WIDTH,
      UI_SCREEN_HEIGHT - UI_SIDEBAR_HEADER);

  lv_obj_align(list, LV_ALIGN_TOP_LEFT, 0, UI_SIDEBAR_HEADER);

  lv_obj_set_flex_flow(list, LV_FLEX_FLOW_COLUMN);

  lv_obj_set_style_pad_left(list, UI_SPACE_3, 0);
  lv_obj_set_style_pad_right(list, UI_SPACE_3, 0);
  lv_obj_set_style_pad_bottom(list, UI_SPACE_3, 0);
  lv_obj_set_style_pad_row(list, UI_SPACE_2, 0);

  lv_obj_add_flag(list, LV_OBJ_FLAG_SCROLLABLE);
  lv_obj_set_scroll_dir(list, LV_DIR_VER);
  lv_obj_set_scrollbar_mode(list, LV_SCROLLBAR_MODE_AUTO);

  lv_obj_set_style_bg_color(list,
      UI_COLOR_MUTED, LV_PART_SCROLLBAR);

  lv_obj_set_style_bg_opa(list,
      LV_OPA_COVER, LV_PART_SCROLLBAR);

  lv_obj_set_style_width(list, 4, LV_PART_SCROLLBAR);

  return list;
}

lv_obj_t *ui_list_button_create(lv_obj_t *list, const char *text)
{
  lv_obj_t *button = lv_btn_create(list);
  lv_obj_remove_style_all(button);
  lv_obj_set_style_opa(button, LV_OPA_40, LV_STATE_DISABLED);

  lv_obj_set_size(button, lv_pct(100), UI_STATION_HEIGHT);

  lv_obj_set_style_radius(button, UI_RADIUS_SMALL, 0);
  lv_obj_set_style_bg_color(button, UI_COLOR_SURFACE, 0);
  lv_obj_set_style_bg_opa(button, LV_OPA_COVER, 0);

  // Pressed state

  lv_obj_set_style_bg_color(button,
      UI_COLOR_SELECTED, LV_STATE_PRESSED);

  // Selected state

  lv_obj_set_style_bg_color(button,
      UI_COLOR_SELECTED, LV_STATE_CHECKED);

  lv_obj_set_style_border_color(button,
      UI_COLOR_PRIMARY, LV_STATE_CHECKED);

  lv_obj_set_style_border_width(button, 4, LV_STATE_CHECKED);

  lv_obj_set_style_border_side(button,
      LV_BORDER_SIDE_LEFT, LV_STATE_CHECKED);

  lv_obj_t *label = ui_label_create(
      button, UI_FONT_STATION, UI_COLOR_PRIMARY, text);

  lv_obj_set_width(label, 160);
  lv_label_set_long_mode(label, LV_LABEL_LONG_DOT);
  lv_obj_align(label, LV_ALIGN_LEFT_MID, UI_SPACE_4, 0);

  return button;
}

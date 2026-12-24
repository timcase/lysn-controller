#include "ui_update.h"

#include <stdio.h>
#include <string.h>

#include "esp_app_desc.h"

#include "device.h"
#include "display.h"
#include "ui_components.h"
#include "ui_theme.h"
#include "update_service.h"

#define POLL_MS 250
#define MARGIN 48
#define TEXT_WIDTH (UI_SCREEN_WIDTH - 2 * MARGIN)
#define BUTTON_WIDTH 200
#define MESSAGE_SIZE 160

/* The Device page section */
static struct {
  lv_obj_t *value;
  lv_obj_t *check;
  lv_obj_t *install;
  lv_obj_t *note;
  lv_obj_t *return_to;
  uint32_t width;
} section;

/* The install screen; screen is NULL when it isn't open */
static struct {
  lv_obj_t *screen;
  lv_obj_t *message;
  lv_obj_t *bar;
  lv_obj_t *cancel;
  lv_obj_t *confirm;
  lv_timer_t *timer;
  bool started;
} install;

/* Why a check or an install failed, in words for the screen */
static const char *explain(firmware_result_t result)
{
  switch (result) {
    case FIRMWARE_NETWORK:
      return "Couldn't reach the update server. Check the network and "
        "try again.";
    case FIRMWARE_BAD_MANIFEST:
      return "The update server sent information that can't be read.";
    case FIRMWARE_INCOMPATIBLE:
      return "The release on the server isn't made for this controller.";
    case FIRMWARE_TOO_LARGE:
      return "The release is too large for this controller.";
    case FIRMWARE_ROLLED_BACK:
      return "The offered version failed to start here before, so it "
        "won't be installed again.";
    case FIRMWARE_SETTINGS:
      return "Your settings couldn't be kept, so nothing was installed.";
    case FIRMWARE_DOWNLOAD:
      return "The download was interrupted. The installed version "
        "hasn't changed.";
    case FIRMWARE_INVALID_IMAGE:
      return "The download failed verification and was discarded. The "
        "installed version hasn't changed.";
    case FIRMWARE_UNCONFIRMED:
      return "The new firmware is still being checked. Try again in a "
        "minute.";
    case FIRMWARE_BUSY:
      return "The update couldn't start. Try again, or restart the "
        "controller.";
    default:
      return "The update failed. The installed version hasn't changed.";
  }
}

/* Unchanged text is left alone so that it isn't redrawn */
static void set_text(lv_obj_t *label, const char *text)
{
  if (strcmp(lv_label_get_text(label), text) != 0) {
    lv_label_set_text(label, text);
  }
}

static void set_shown(lv_obj_t *obj, bool shown)
{
  if (shown) {
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_HIDDEN);
  } else {
    lv_obj_add_flag(obj, LV_OBJ_FLAG_HIDDEN);
  }
}

static void set_enabled(lv_obj_t *button, bool enabled)
{
  if (enabled) {
    lv_obj_clear_state(button, LV_STATE_DISABLED);
  } else {
    lv_obj_add_state(button, LV_STATE_DISABLED);
  }
}

static void close_install(void)
{
  lv_scr_load(section.return_to);
  lv_timer_del(install.timer);
  /* Deferred: this runs inside an event of one of its children */
  lv_obj_del_async(install.screen);
  install.screen = NULL;
}

/* Cancel before starting, or Back after a failure */
static void cancel_clicked_cb(lv_event_t *event)
{
  close_install();
  ui_update_refresh();
}

/* Install before starting, or Retry after a failure */
static void confirm_clicked_cb(lv_event_t *event)
{
  if (!install.started) {
    if (update_service_install()) {
      install.started = true;
      display_keep_awake(true);
      set_shown(install.cancel, false);
      set_shown(install.confirm, false);
      set_shown(install.bar, true);
    }
    return;
  }

  /* Check again from the start, and ask again before installing */
  update_service_check();
  close_install();
  ui_update_refresh();
}

static void show_failure(const char *text)
{
  display_keep_awake(false);
  set_shown(install.bar, false);
  set_text(install.message, text);
  set_text(lv_obj_get_child(install.cancel, 0), "Back");
  set_shown(install.cancel, true);
}

static void install_timer_cb(lv_timer_t *timer)
{
  update_status_t status;
  char text[MESSAGE_SIZE];

  if (!install.started) {
    return;
  }

  update_service_get(&status);

  switch (status.state) {
    case UPDATE_DOWNLOADING:
      snprintf(text, sizeof(text), "Downloading version %s: %d%%. Keep "
          "the power connected.", status.version, status.percent);
      set_text(install.message, text);
      lv_bar_set_value(install.bar, status.percent, LV_ANIM_OFF);
      break;
    case UPDATE_VERIFYING:
      set_text(install.message,
          "Verifying the download. Keep the power connected.");
      lv_bar_set_value(install.bar, 100, LV_ANIM_OFF);
      break;
    case UPDATE_RESTARTING:
      set_text(install.message, "Update verified. Restarting...");
      lv_bar_set_value(install.bar, 100, LV_ANIM_OFF);
      break;
    case UPDATE_RESTART_FAILED:
      show_failure("The update is installed. Turn the power off and on "
          "to finish.");
      set_shown(install.cancel, false);
      lv_timer_pause(timer);
      break;
    case UPDATE_INSTALL_FAILED:
      show_failure(explain(status.result));
      set_text(lv_obj_get_child(install.confirm, 0), "Retry");
      set_shown(install.confirm, true);
      lv_timer_pause(timer);
      break;
    default:
      break;
  }
}

/* A full screen with no way out once the install has started */
static void open_install(lv_event_t *event)
{
  update_status_t status;
  char text[MESSAGE_SIZE];

  update_service_get(&status);

  if (install.screen != NULL || status.state != UPDATE_AVAILABLE) {
    return;
  }

  install.started = false;
  install.screen = lv_obj_create(NULL);
  ui_style_screen(install.screen);

  lv_obj_t *title = ui_heading_create(install.screen, "FIRMWARE UPDATE");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, MARGIN, MARGIN);

  snprintf(text, sizeof(text), "Install version %s? The controller "
      "restarts when it's ready. Music keeps playing, but these controls "
      "are unavailable until then.", status.version);
  install.message = ui_label_create(
      install.screen, UI_FONT_STATION, UI_COLOR_PRIMARY, text);
  lv_obj_set_width(install.message, TEXT_WIDTH);
  lv_label_set_long_mode(install.message, LV_LABEL_LONG_WRAP);
  lv_obj_align(install.message, LV_ALIGN_TOP_LEFT, MARGIN, 120);

  install.bar = lv_bar_create(install.screen);
  lv_obj_set_size(install.bar, TEXT_WIDTH, UI_SPACE_4);
  lv_obj_align(install.bar, LV_ALIGN_TOP_LEFT, MARGIN, 220);
  lv_obj_set_style_bg_color(install.bar, UI_COLOR_SELECTED, 0);
  lv_obj_set_style_bg_color(install.bar,
      UI_COLOR_PRIMARY, LV_PART_INDICATOR);
  set_shown(install.bar, false);

  install.cancel = ui_button_create(install.screen, "Cancel", false);
  lv_obj_set_width(install.cancel, BUTTON_WIDTH);
  lv_obj_align(install.cancel, LV_ALIGN_BOTTOM_LEFT, MARGIN, -MARGIN);
  lv_obj_add_event_cb(install.cancel,
      cancel_clicked_cb, LV_EVENT_CLICKED, NULL);

  install.confirm = ui_button_create(install.screen, "Install", true);
  lv_obj_set_width(install.confirm, BUTTON_WIDTH);
  lv_obj_align(install.confirm, LV_ALIGN_BOTTOM_RIGHT, -MARGIN, -MARGIN);
  lv_obj_add_event_cb(install.confirm,
      confirm_clicked_cb, LV_EVENT_CLICKED, NULL);

  install.timer = lv_timer_create(install_timer_cb, POLL_MS, NULL);
  lv_scr_load(install.screen);
}

static void check_clicked_cb(lv_event_t *event)
{
  update_service_check();
  ui_update_refresh();
}

void ui_update_refresh(void)
{
  update_status_t status;
  char text[MESSAGE_SIZE];
  const char *button = "Check for updates";

  update_service_get(&status);

  switch (status.state) {
    case UPDATE_CHECKING:
      snprintf(text, sizeof(text), "Checking...");
      break;
    case UPDATE_UP_TO_DATE:
      snprintf(text, sizeof(text), "No update available");
      break;
    case UPDATE_AVAILABLE:
      snprintf(text, sizeof(text), "Version %s is available",
          status.version);
      break;
    case UPDATE_CHECK_FAILED:
    case UPDATE_INSTALL_FAILED:
      snprintf(text, sizeof(text), "%s", explain(status.result));
      button = "Retry";
      break;
    case UPDATE_RESTART_FAILED:
      snprintf(text, sizeof(text), "Installed. Turn the power off and on");
      break;
    case UPDATE_IDLE:
      snprintf(text, sizeof(text), "%s", update_service_configured()
          ? "Not checked" : "No update server is set up in this firmware");
      break;
    default:
      snprintf(text, sizeof(text), "Installing...");
      break;
  }

  set_text(section.value, text);
  set_text(lv_obj_get_child(section.check, 0), button);
  set_enabled(section.check, update_service_configured() &&
      !update_service_busy() && status.state != UPDATE_RESTART_FAILED);
  set_shown(lv_obj_get_parent(section.install),
      status.state == UPDATE_AVAILABLE);

  if (status.rolled_back[0] != '\0') {
    snprintf(text, sizeof(text), "Version %s didn't start correctly, so "
        "version %s was restored.", status.rolled_back,
        esp_app_get_description()->version);
    set_text(section.note, text);
  }

  set_shown(section.note, status.rolled_back[0] != '\0');
}

/* A button in a transparent holder, to space it from what is above */
static lv_obj_t *create_button(lv_obj_t *page, const char *text,
    bool primary, lv_event_cb_t clicked)
{
  lv_obj_t *holder = lv_obj_create(page);
  lv_obj_remove_style_all(holder);
  lv_obj_set_size(holder, section.width, UI_TOUCH_MIN + UI_SPACE_4);
  lv_obj_clear_flag(holder, LV_OBJ_FLAG_SCROLLABLE);

  lv_obj_t *button = ui_button_create(holder, text, primary);
  lv_obj_set_width(button, BUTTON_WIDTH);
  lv_obj_align(button, LV_ALIGN_BOTTOM_LEFT, 0, 0);
  lv_obj_add_event_cb(button, clicked, LV_EVENT_CLICKED, NULL);

  return button;
}

void ui_update_create_section(lv_obj_t *page, lv_obj_t *status_value,
    lv_obj_t *settings_screen)
{
  section.value = status_value;
  section.return_to = settings_screen;
  section.width = lv_obj_get_style_width(page, 0);

  section.note = ui_label_create(
      page, UI_FONT_CAPTION, UI_COLOR_PRIMARY, "");
  lv_obj_set_width(section.note, section.width);
  lv_label_set_long_mode(section.note, LV_LABEL_LONG_WRAP);
  lv_obj_set_style_pad_top(section.note, UI_SPACE_4, 0);

  section.check = create_button(
      page, "Check for updates", false, check_clicked_cb);
  section.install = create_button(
      page, "Install update", true, open_install);

  ui_update_refresh();
}

static void dismiss_clicked_cb(lv_event_t *event)
{
  update_service_dismiss_rollback();
  lv_obj_del_async(lv_event_get_user_data(event));
}

static void create_notice(const update_status_t *status)
{
  char text[MESSAGE_SIZE];

  /* Covers the screen, so that nothing behind it takes a touch */
  lv_obj_t *notice = lv_obj_create(lv_layer_top());
  lv_obj_remove_style_all(notice);
  lv_obj_set_size(notice, UI_SCREEN_WIDTH, UI_SCREEN_HEIGHT);
  ui_style_screen(notice);

  lv_obj_t *title = ui_heading_create(notice, "UPDATE ROLLED BACK");
  lv_obj_align(title, LV_ALIGN_TOP_LEFT, MARGIN, MARGIN);

  snprintf(text, sizeof(text), "Version %s didn't start correctly, so "
      "version %s was restored. Your settings are unchanged.",
      status->rolled_back, esp_app_get_description()->version);
  lv_obj_t *message = ui_label_create(
      notice, UI_FONT_STATION, UI_COLOR_PRIMARY, text);
  lv_obj_set_width(message, TEXT_WIDTH);
  lv_label_set_long_mode(message, LV_LABEL_LONG_WRAP);
  lv_obj_align(message, LV_ALIGN_TOP_LEFT, MARGIN, 120);

  lv_obj_t *ok = ui_button_create(notice, "OK", true);
  lv_obj_set_width(ok, BUTTON_WIDTH);
  lv_obj_align(ok, LV_ALIGN_BOTTOM_RIGHT, -MARGIN, -MARGIN);
  lv_obj_add_event_cb(ok, dismiss_clicked_cb, LV_EVENT_CLICKED, notice);
}

/* The lookup finishes shortly after startup */
static void rollback_timer_cb(lv_timer_t *timer)
{
  update_status_t status;

  update_service_get(&status);

  if (status.rollback_unseen) {
    create_notice(&status);
    lv_timer_del(timer);
  } else if (lv_tick_get() > 30000) {
    lv_timer_del(timer);
  }
}

void ui_update_watch_rollback(void)
{
  lv_timer_create(rollback_timer_cb, 1000, NULL);
}

#ifndef LYSN_UI_TEXT_ENTRY_H
#define LYSN_UI_TEXT_ENTRY_H

#include <stdbool.h>
#include <stddef.h>
#include "lvgl.h"

/*
 * A full screen editor with up to two single line fields, plain text
 * and a masked password, and a keyboard. With neither field it only
 * asks for confirmation. LVGL thread only. The screen and its widgets
 * exist only while it is open.
 */

typedef struct {
  const char *title;
  const char *text;         /* initial contents, copied; NULL = none */
  const char *placeholder;  /* shown while the text is empty */
  const char *hint;         /* shown until there is an error */
  const char *submit_label;
  uint32_t max_length;
  bool destructive;         /* submitting destroys data */
  bool password;            /* add a password field, never prefilled */
  uint32_t password_max_length;
  bool full_keyboard;       /* all of printable ASCII, not URL keys */
  /*
   * Called with the entered text, "" without that field, and password,
   * NULL without one; both are valid during the call only. Write what
   * to tell the user into message. Returning true locks the editor,
   * which then stays open until the caller restarts the device; false
   * lets the user retry. title, placeholder, hint and submit_label
   * must outlive the editor.
   */
  bool (*submit)(const char *text, const char *password,
      char *message, size_t size, void *context);
  void *context;
} ui_text_entry_config_t;

/*
 * Cancelling loads return_screen, which must never be deleted. Does
 * nothing if an editor is already open.
 */
void ui_text_entry_open(const ui_text_entry_config_t *config,
    lv_obj_t *return_screen);

#endif

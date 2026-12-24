#include "ui_config_editor.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "settings.h"
#include "ui_text_entry.h"

/* Long enough to read the confirmation */
#define RESTART_DELAY_MS 1500
#define RESTART_STACK_SIZE 4096
#define RESTART_CORE 0

typedef struct {
  const char *title;
  const char *hint;
  size_t offset;            /* of the string in settings_t */
  esp_err_t (*set)(const char *value);
  bool https_allowed;
} field_t;

static const field_t fields[UI_CONFIG_COUNT] = {
  [UI_CONFIG_AZURACAST_URL] = {
    .title = "AZURACAST SERVER URL",
    .hint = "For example https://radio.example.com or "
            "http://192.168.1.10:8080",
    .offset = offsetof(settings_t, azuracast_url),
    .set = settings_set_azuracast_url,
    .https_allowed = true,
  },
  [UI_CONFIG_LMS_URL] = {
    .title = "LMS SERVER URL",
    .hint = "For example http://lms.local:9000 (http only)",
    .offset = offsetof(settings_t, lms_url),
    .set = settings_set_lms_url,
  },
  [UI_CONFIG_LMS_PLAYER] = {
    .offset = offsetof(settings_t, lms_player_id),
    .set = settings_set_lms_player_id,
  },
};

/* Copy a field's current value, without keeping the Wi-Fi password */
static bool read_field(const field_t *field, char *out)
{
  /* Too big for the LVGL task's stack, and only needed briefly */
  settings_t *settings = malloc(sizeof(*settings));
  bool read = settings != NULL && settings_get(settings) == ESP_OK;

  if (read) {
    strlcpy(out, (const char *)settings + field->offset,
        SETTINGS_URL_SIZE);
  }

  if (settings != NULL) {
    memset(settings, 0, sizeof(*settings));
    free(settings);
  }

  return read;
}

/*
 * Say why the settings module rejected a URL. This only words the
 * message; the module alone decides what is valid.
 */
static const char *rejection(const field_t *field, const char *url)
{
  size_t length = strlen(url);
  bool http = strncmp(url, "http://", 7) == 0;
  bool https = strncmp(url, "https://", 8) == 0;

  if (length == 0) {
    return "Enter a server address.";
  }
  if (https && !field->https_allowed) {
    return "LMS supports http:// only, not https://.";
  }
  if (!http && !https) {
    return field->https_allowed
      ? "Start the address with http:// or https://."
      : "Start the address with http://.";
  }
  if (url[length - 1] == '/') {
    return "Remove the / at the end.";
  }

  return "Check the host name, IP address and port (1 to 65535).";
}

/*
 * Restarting from the LVGL task, on core 1, often hung until the RTC
 * watchdog reset the chip, so restart from a task on core 0.
 */
static void restart_task(void *arg)
{
  vTaskDelay(pdMS_TO_TICKS(RESTART_DELAY_MS));
  esp_restart();
}

static void save_error(esp_err_t err, char *message, size_t size)
{
  if (err == ESP_ERR_INVALID_VERSION) {
    snprintf(message, size, "Not saved: the stored settings are "
        "from newer firmware.");
  } else {
    snprintf(message, size, "Not saved: storage error (%s).",
        esp_err_to_name(err));
  }
}

static void restart(char *message, size_t size)
{
  if (xTaskCreatePinnedToCore(restart_task, "restart",
        RESTART_STACK_SIZE, NULL, 5, NULL, RESTART_CORE) != pdPASS) {
    snprintf(message, size, "Saved. Turn the power off and on to "
        "apply it.");
  } else {
    snprintf(message, size, "Saved. Restarting...");
  }
}

/* Say why the settings module rejected the credentials */
static const char *wifi_rejection(settings_t *scratch,
    const char *ssid, const char *password)
{
  bool long_ssid = strlcpy(scratch->wifi_ssid, ssid,
      sizeof(scratch->wifi_ssid)) >= sizeof(scratch->wifi_ssid);

  strlcpy(scratch->wifi_password, password,
      sizeof(scratch->wifi_password));

  if (long_ssid ||
      (settings_validate(scratch) & SETTINGS_FIELD_WIFI_SSID)) {
    return "Enter a network name of up to 32 bytes.";
  }

  return "A password has 8 to 63 characters, or 64 hex digits.";
}

bool ui_config_save_wifi(const char *ssid, const char *password,
    char *message, size_t size)
{
  /* The saved settings, to restore, then room to check new ones */
  settings_t *settings = calloc(2, sizeof(*settings));
  bool saved = false;

  if (settings == NULL || settings_get(&settings[0]) != ESP_OK) {
    snprintf(message, size, "Not saved: settings are unavailable.");
  } else if (settings_set_wifi(ssid, password) != ESP_OK) {
    settings[1] = settings[0];
    snprintf(message, size, "%s",
        wifi_rejection(&settings[1], ssid, password));
  } else {
    esp_err_t err = settings_save();

    if (err != ESP_OK) {
      /* Keep memory in step with what is stored */
      settings_set_wifi(settings[0].wifi_ssid,
          settings[0].wifi_password);
      save_error(err, message, size);
    } else {
      saved = true;
      restart(message, size);
    }
  }

  if (settings != NULL) {
    memset(settings, 0, 2 * sizeof(*settings));
    free(settings);
  }

  return saved;
}

bool ui_config_save(ui_config_field_t id, const char *value,
    char *message, size_t size)
{
  const field_t *field = &fields[id];
  char previous[SETTINGS_URL_SIZE];

  if (!read_field(field, previous)) {
    snprintf(message, size, "Not saved: settings are unavailable.");
    return false;
  }

  if (field->set(value) != ESP_OK) {
    snprintf(message, size, "%s", id == UI_CONFIG_LMS_PLAYER
        ? "Not saved: that player ID isn't supported."
        : rejection(field, value));
    return false;
  }

  esp_err_t err = settings_save();

  if (err != ESP_OK) {
    /* Keep memory in step with what is stored */
    field->set(previous);

    save_error(err, message, size);
    return false;
  }

  restart(message, size);
  return true;
}

static bool submit(const char *text, const char *password,
    char *message, size_t size, void *context)
{
  return ui_config_save((ui_config_field_t)(uintptr_t)context, text,
      message, size);
}

void ui_config_editor_open(ui_config_field_t field,
    lv_obj_t *return_screen)
{
  char value[SETTINGS_URL_SIZE];

  if (!read_field(&fields[field], value)) {
    return;
  }

  ui_text_entry_config_t config = {
    .title = fields[field].title,
    .text = value,
    .hint = fields[field].hint,
    .submit_label = "Save and restart",
    .max_length = SETTINGS_URL_SIZE - 1,
    .submit = submit,
    .context = (void *)(uintptr_t)field,
  };

  ui_text_entry_open(&config, return_screen);
}

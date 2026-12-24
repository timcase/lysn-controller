#ifndef LYSN_SETTINGS_H
#define LYSN_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>
#include "esp_err.h"

/*
 * Persistent device settings, stored in NVS.
 *
 * All functions except settings_validate() and settings_get_defaults()
 * require settings_init(). Every function is safe to call from any task,
 * but none may be called from an ISR.
 */

/*
 * Firmware being tried after an OTA update must not write a newer schema
 * before it is accepted: rolling back would then lose the settings.
 */
#define SETTINGS_SCHEMA_VERSION 1

/* Buffer sizes, including the terminating NUL */
#define SETTINGS_WIFI_SSID_SIZE 33
#define SETTINGS_WIFI_PASSWORD_SIZE 65
#define SETTINGS_URL_SIZE 192
#define SETTINGS_LMS_PLAYER_ID_SIZE 64

#define SETTINGS_BRIGHTNESS_MIN 1
#define SETTINGS_BRIGHTNESS_MAX 100
#define SETTINGS_SLEEP_TIMEOUT_MIN_S 10
#define SETTINGS_SLEEP_TIMEOUT_MAX_S 86400

typedef struct {
    char wifi_ssid[SETTINGS_WIFI_SSID_SIZE];
    char wifi_password[SETTINGS_WIFI_PASSWORD_SIZE];
    char azuracast_url[SETTINGS_URL_SIZE];  /* base URL, no trailing / */
    char lms_url[SETTINGS_URL_SIZE];        /* as above, http only */
    char lms_player_id[SETTINGS_LMS_PLAYER_ID_SIZE]; /* "" = discover */
    uint8_t brightness;                     /* percent */
    uint32_t sleep_timeout_s;               /* 0 = disabled */
} settings_t;

/* Bits returned by settings_validate() */
#define SETTINGS_FIELD_WIFI_SSID (1u << 0)
#define SETTINGS_FIELD_WIFI_PASSWORD (1u << 1)
#define SETTINGS_FIELD_AZURACAST_URL (1u << 2)
#define SETTINGS_FIELD_LMS_URL (1u << 3)
#define SETTINGS_FIELD_LMS_PLAYER_ID (1u << 4)
#define SETTINGS_FIELD_BRIGHTNESS (1u << 5)
#define SETTINGS_FIELD_SLEEP_TIMEOUT (1u << 6)

/* What settings_init() found in NVS */
typedef enum {
    SETTINGS_STORE_EMPTY,      /* nothing saved: defaults */
    SETTINGS_STORE_LOADED,     /* all saved values used */
    SETTINGS_STORE_REPAIRED,   /* some invalid fields use defaults */
    SETTINGS_STORE_CORRUPT,    /* unreadable or malformed: defaults */
    SETTINGS_STORE_NEWER,      /* from newer firmware: defaults */
} settings_store_t;

/*
 * Initialize NVS (for the whole application) and load the settings.
 * Bad stored settings are not an error: defaults are used and the
 * stored data is left alone until the next save or reset. An error
 * means NVS itself could not be initialized.
 */
esp_err_t settings_init(void);

settings_store_t settings_store_status(void);

/* Copy the current settings */
esp_err_t settings_get(settings_t *out);

void settings_get_defaults(settings_t *out);

/* True if the ID can be saved; "" means automatic discovery */
bool settings_valid_lms_player_id(const char *player_id);

/* Return a mask of invalid SETTINGS_FIELD_* bits; 0 means valid */
uint32_t settings_validate(const settings_t *settings);

/*
 * Setters change the settings in memory only; call settings_save() to
 * persist them. An invalid value returns ESP_ERR_INVALID_ARG and
 * changes nothing.
 */
esp_err_t settings_set_wifi(const char *ssid, const char *password);
esp_err_t settings_set_azuracast_url(const char *url);
esp_err_t settings_set_lms_url(const char *url);
esp_err_t settings_set_lms_player_id(const char *player_id);
esp_err_t settings_set_brightness(uint8_t percent);
esp_err_t settings_set_sleep_timeout(uint32_t seconds);

/*
 * Persist the current settings atomically. Returns
 * ESP_ERR_INVALID_VERSION, without writing, if NVS holds settings from
 * newer firmware; settings_reset() discards them.
 */
esp_err_t settings_save(void);

/* Erase the stored settings and return to the defaults */
esp_err_t settings_reset(void);

#endif

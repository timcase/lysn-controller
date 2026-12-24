#include "settings.h"
#include "sdkconfig.h"

/* Release images must not carry anyone's network credentials */
#if CONFIG_LYSN_NO_COMPILED_CREDENTIALS
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#else
#include "wifi_credentials.h"
#endif

#include <stdbool.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#include "nvs_flash.h"

static const char *TAG = "lysn_settings";

#define NAMESPACE "settings"
#define KEY "config"

#define DEFAULT_AZURACAST_URL "https://radio.lysn.bar"
#define DEFAULT_LMS_URL "http://hancock.lan:9000"
#define DEFAULT_BRIGHTNESS 100
#define DEFAULT_SLEEP_TIMEOUT_S 0

_Static_assert(sizeof(WIFI_SSID) <= SETTINGS_WIFI_SSID_SIZE,
               "WIFI_SSID is too long");
_Static_assert(sizeof(WIFI_PASSWORD) <= SETTINGS_WIFI_PASSWORD_SIZE,
               "WIFI_PASSWORD is too long");

/* The NVS blob. Changing this layout requires a new schema version. */
typedef struct {
    uint32_t version;
    settings_t values;
} stored_t;

_Static_assert(sizeof(stored_t) == 556, "stored layout changed");

static SemaphoreHandle_t mutex;
static settings_t current;
static settings_store_t store_status;
/* Scratch space for NVS transfers, guarded by the mutex */
static stored_t scratch;

/* Length of a string in a fixed buffer, or -1 if unterminated */
static int bounded_length(const char *value, size_t size)
{
    const char *end = memchr(value, '\0', size);

    return end == NULL ? -1 : (int)(end - value);
}

static bool all_in_range(const char *value, char low, char high)
{
    for (; *value != '\0'; value++) {
        if (*value < low || *value > high) {
            return false;
        }
    }

    return true;
}

/* SSIDs may hold UTF-8, so only control characters are rejected */
static bool valid_ssid(const char *ssid)
{
    int length = bounded_length(ssid, SETTINGS_WIFI_SSID_SIZE);

    if (length < 1) {
        return false;
    }

    for (int i = 0; i < length; i++) {
        unsigned char c = ssid[i];

        if (c < 0x20 || c == 0x7f) {
            return false;
        }
    }

    return true;
}

/* Empty (open network), a WPA passphrase, or a 64 digit hex key */
static bool valid_password(const char *password)
{
    int length = bounded_length(password, SETTINGS_WIFI_PASSWORD_SIZE);

    if (length == 0) {
        return true;
    }

    if (length == 64) {
        return strspn(password, "0123456789abcdefABCDEF") == 64;
    }

    return length >= 8 && length <= 63 &&
           all_in_range(password, ' ', '~');
}

/*
 * http(s)://host[:port][/path] without userinfo, query, fragment or a
 * trailing slash, so that API paths can be appended.
 */
static bool valid_url(const char *url)
{
    if (bounded_length(url, SETTINGS_URL_SIZE) < 0 ||
        !all_in_range(url, '!', '~') ||
        strpbrk(url, "@?#\"\\") != NULL) {
        return false;
    }

    const char *host;

    if (strncmp(url, "http://", 7) == 0) {
        host = url + 7;
    } else if (strncmp(url, "https://", 8) == 0) {
        host = url + 8;
    } else {
        return false;
    }

    const char *end;

    if (*host == '[') {
        /* IPv6 literal */
        size_t digits = strspn(host + 1, "0123456789abcdefABCDEF:.");

        if (digits == 0 || host[digits + 1] != ']') {
            return false;
        }

        end = host + digits + 2;
    } else {
        size_t length = strspn(
            host,
            "abcdefghijklmnopqrstuvwxyz"
            "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
            "0123456789.-_");

        if (length == 0) {
            return false;
        }

        end = host + length;
    }

    if (*end == ':') {
        uint32_t port = 0;
        const char *digit = end + 1;

        for (; *digit >= '0' && *digit <= '9'; digit++) {
            port = port * 10 + (uint32_t)(*digit - '0');

            if (port > 65535) {
                return false;
            }
        }

        if (port == 0) {
            return false;
        }

        end = digit;
    }

    if (*end == '\0') {
        return true;
    }

    return *end == '/' && url[strlen(url) - 1] != '/';
}

/* LMS is reached over plain HTTP only */
static bool valid_lms_url(const char *url)
{
    return valid_url(url) && strncmp(url, "http://", 7) == 0;
}

/* lms.c puts the ID into JSON unescaped, so forbid quotes and \ */
static bool valid_player_id(const char *player_id)
{
    return bounded_length(player_id, SETTINGS_LMS_PLAYER_ID_SIZE) >= 0 &&
           all_in_range(player_id, '!', '~') &&
           strpbrk(player_id, "\"\\") == NULL;
}

bool settings_valid_lms_player_id(const char *player_id)
{
    return player_id != NULL && valid_player_id(player_id);
}

static bool valid_brightness(uint8_t percent)
{
    return percent >= SETTINGS_BRIGHTNESS_MIN &&
           percent <= SETTINGS_BRIGHTNESS_MAX;
}

static bool valid_sleep_timeout(uint32_t seconds)
{
    return seconds == 0 ||
           (seconds >= SETTINGS_SLEEP_TIMEOUT_MIN_S &&
            seconds <= SETTINGS_SLEEP_TIMEOUT_MAX_S);
}

uint32_t settings_validate(const settings_t *settings)
{
    uint32_t invalid = 0;

    if (!valid_ssid(settings->wifi_ssid)) {
        invalid |= SETTINGS_FIELD_WIFI_SSID;
    }
    if (!valid_password(settings->wifi_password)) {
        invalid |= SETTINGS_FIELD_WIFI_PASSWORD;
    }
    if (!valid_url(settings->azuracast_url)) {
        invalid |= SETTINGS_FIELD_AZURACAST_URL;
    }
    if (!valid_lms_url(settings->lms_url)) {
        invalid |= SETTINGS_FIELD_LMS_URL;
    }
    if (!valid_player_id(settings->lms_player_id)) {
        invalid |= SETTINGS_FIELD_LMS_PLAYER_ID;
    }
    if (!valid_brightness(settings->brightness)) {
        invalid |= SETTINGS_FIELD_BRIGHTNESS;
    }
    if (!valid_sleep_timeout(settings->sleep_timeout_s)) {
        invalid |= SETTINGS_FIELD_SLEEP_TIMEOUT;
    }

    return invalid;
}

void settings_get_defaults(settings_t *out)
{
    /* Zero the padding too, since the struct is written to flash */
    memset(out, 0, sizeof(*out));
    strlcpy(out->wifi_ssid, WIFI_SSID, sizeof(out->wifi_ssid));
    strlcpy(out->wifi_password, WIFI_PASSWORD,
            sizeof(out->wifi_password));
    strlcpy(out->azuracast_url, DEFAULT_AZURACAST_URL,
            sizeof(out->azuracast_url));
    strlcpy(out->lms_url, DEFAULT_LMS_URL, sizeof(out->lms_url));
    out->brightness = DEFAULT_BRIGHTNESS;
    out->sleep_timeout_s = DEFAULT_SLEEP_TIMEOUT_S;
}

/* Replace each invalid field of current with its default */
static void repair(uint32_t invalid)
{
    settings_get_defaults(&scratch.values);

#define REPAIR(bit, field)                                      \
    if (invalid & (bit)) {                                      \
        memcpy(&current.field, &scratch.values.field,           \
               sizeof(current.field));                          \
    }

    /* A saved password is useless with another network's name */
    REPAIR(SETTINGS_FIELD_WIFI_SSID | SETTINGS_FIELD_WIFI_PASSWORD,
           wifi_ssid);
    REPAIR(SETTINGS_FIELD_WIFI_SSID | SETTINGS_FIELD_WIFI_PASSWORD,
           wifi_password);
    REPAIR(SETTINGS_FIELD_AZURACAST_URL, azuracast_url);
    REPAIR(SETTINGS_FIELD_LMS_URL, lms_url);
    REPAIR(SETTINGS_FIELD_LMS_PLAYER_ID, lms_player_id);
    REPAIR(SETTINGS_FIELD_BRIGHTNESS, brightness);
    REPAIR(SETTINGS_FIELD_SLEEP_TIMEOUT, sleep_timeout_s);

#undef REPAIR
}

/* Read the blob into scratch and report its size */
static esp_err_t read_blob(size_t *size)
{
    nvs_handle_t handle;
    esp_err_t ret = nvs_open(NAMESPACE, NVS_READONLY, &handle);

    if (ret != ESP_OK) {
        return ret;
    }

    memset(&scratch, 0, sizeof(scratch));
    *size = 0;
    ret = nvs_get_blob(handle, KEY, NULL, size);

    if (ret == ESP_OK) {
        if (*size <= sizeof(scratch)) {
            ret = nvs_get_blob(handle, KEY, &scratch, size);
        } else {
            /* Larger than this schema; only the version matters */
            ret = ESP_ERR_NVS_INVALID_LENGTH;
        }
    }

    nvs_close(handle);
    return ret;
}

/*
 * A newer, larger blob can't be read partially, so read it into a
 * temporary buffer to learn its version.
 */
static uint32_t oversized_version(size_t size)
{
    uint32_t version = 0;
    nvs_handle_t handle;
    void *buffer = malloc(size);

    if (buffer != NULL &&
        nvs_open(NAMESPACE, NVS_READONLY, &handle) == ESP_OK) {

        if (nvs_get_blob(handle, KEY, buffer, &size) == ESP_OK) {
            memcpy(&version, buffer, sizeof(version));
        }

        nvs_close(handle);
    }

    free(buffer);
    return version;
}

static settings_store_t load(void)
{
    settings_get_defaults(&current);

    size_t size = 0;
    esp_err_t ret = read_blob(&size);

    if (ret == ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGI(TAG, "No saved settings, using defaults");
        return SETTINGS_STORE_EMPTY;
    }

    uint32_t version = scratch.version;

    if (ret == ESP_ERR_NVS_INVALID_LENGTH && size > sizeof(scratch)) {
        version = oversized_version(size);
        ret = ESP_OK;
    }

    if (ret == ESP_OK && size >= sizeof(version) &&
        version > SETTINGS_SCHEMA_VERSION) {

        ESP_LOGW(TAG, "Saved settings are from newer firmware "
                      "(schema %u), using defaults",
                 (unsigned)version);
        return SETTINGS_STORE_NEWER;
    }

    /* Future versions of this function migrate older schemas here */
    if (ret != ESP_OK || size != sizeof(scratch) ||
        version != SETTINGS_SCHEMA_VERSION) {

        ESP_LOGW(TAG, "Saved settings are malformed (%s, %u bytes), "
                      "using defaults",
                 esp_err_to_name(ret), (unsigned)size);
        return SETTINGS_STORE_CORRUPT;
    }

    current = scratch.values;

    uint32_t invalid = settings_validate(&current);

    if (invalid != 0) {
        /* Log which fields, never their values */
        ESP_LOGW(TAG, "Invalid saved fields (mask 0x%02x), "
                      "using their defaults",
                 (unsigned)invalid);
        repair(invalid);
        return SETTINGS_STORE_REPAIRED;
    }

    ESP_LOGI(TAG, "Loaded saved settings");
    return SETTINGS_STORE_LOADED;
}

esp_err_t settings_init(void)
{
    if (mutex != NULL) {
        return ESP_OK;
    }

    esp_err_t ret = nvs_flash_init();

    if (ret == ESP_ERR_NVS_NO_FREE_PAGES ||
        ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {

        ESP_LOGW(TAG, "Erasing NVS (%s)", esp_err_to_name(ret));
        ret = nvs_flash_erase();

        if (ret == ESP_OK) {
            ret = nvs_flash_init();
        }
    }

    if (ret != ESP_OK) {
        return ret;
    }

    mutex = xSemaphoreCreateMutex();

    if (mutex == NULL) {
        return ESP_ERR_NO_MEM;
    }

    store_status = load();

    settings_get_defaults(&scratch.values);
    uint32_t invalid = settings_validate(&scratch.values);

#if CONFIG_LYSN_NO_COMPILED_CREDENTIALS
    invalid &= ~SETTINGS_FIELD_WIFI_SSID; /* set up on the screen */
#endif

    if (invalid != 0) {
        ESP_LOGE(TAG, "Built-in defaults are invalid (mask 0x%02x)",
                 (unsigned)invalid);
    }

    return ESP_OK;
}

static bool lock(void)
{
    return mutex != NULL &&
           xSemaphoreTake(mutex, portMAX_DELAY) == pdTRUE;
}

static void unlock(void)
{
    xSemaphoreGive(mutex);
}

settings_store_t settings_store_status(void)
{
    settings_store_t status = SETTINGS_STORE_EMPTY;

    if (lock()) {
        status = store_status;
        unlock();
    }

    return status;
}

esp_err_t settings_get(settings_t *out)
{
    if (out == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    *out = current;
    unlock();
    return ESP_OK;
}

/* Replace a string field, clearing any longer old value */
static void assign(char *field, const char *value, size_t size)
{
    memset(field, 0, size);
    strlcpy(field, value, size);
}

/* Also rejects strings that don't fit the field */
static bool fits_and_valid(
    const char *value,
    size_t size,
    bool (*valid)(const char *))
{
    return value != NULL && strnlen(value, size) < size && valid(value);
}

static esp_err_t set_string(
    char *field,
    size_t size,
    const char *value,
    bool (*valid)(const char *))
{
    if (!fits_and_valid(value, size, valid)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    assign(field, value, size);
    unlock();
    return ESP_OK;
}

esp_err_t settings_set_wifi(const char *ssid, const char *password)
{
    if (!fits_and_valid(ssid, SETTINGS_WIFI_SSID_SIZE, valid_ssid) ||
        !fits_and_valid(password, SETTINGS_WIFI_PASSWORD_SIZE,
                        valid_password)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    assign(current.wifi_ssid, ssid, sizeof(current.wifi_ssid));
    assign(current.wifi_password, password,
           sizeof(current.wifi_password));
    unlock();
    return ESP_OK;
}

esp_err_t settings_set_azuracast_url(const char *url)
{
    return set_string(current.azuracast_url,
                      sizeof(current.azuracast_url), url, valid_url);
}

esp_err_t settings_set_lms_url(const char *url)
{
    return set_string(current.lms_url,
                      sizeof(current.lms_url), url, valid_lms_url);
}

esp_err_t settings_set_lms_player_id(const char *player_id)
{
    return set_string(current.lms_player_id,
                      sizeof(current.lms_player_id),
                      player_id, valid_player_id);
}

esp_err_t settings_set_brightness(uint8_t percent)
{
    if (!valid_brightness(percent)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    current.brightness = percent;
    unlock();
    return ESP_OK;
}

esp_err_t settings_set_sleep_timeout(uint32_t seconds)
{
    if (!valid_sleep_timeout(seconds)) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    current.sleep_timeout_s = seconds;
    unlock();
    return ESP_OK;
}

esp_err_t settings_save(void)
{
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = ESP_ERR_INVALID_VERSION;

    if (store_status != SETTINGS_STORE_NEWER) {
        nvs_handle_t handle;
        ret = nvs_open(NAMESPACE, NVS_READWRITE, &handle);

        if (ret == ESP_OK) {
            memset(&scratch, 0, sizeof(scratch));
            scratch.version = SETTINGS_SCHEMA_VERSION;
            scratch.values = current;

            ret = nvs_set_blob(handle, KEY, &scratch, sizeof(scratch));

            if (ret == ESP_OK) {
                ret = nvs_commit(handle);
            }

            nvs_close(handle);
        }

        if (ret == ESP_OK) {
            store_status = SETTINGS_STORE_LOADED;
        } else {
            ESP_LOGE(TAG, "Save failed: %s", esp_err_to_name(ret));
        }
    }

    unlock();
    return ret;
}

esp_err_t settings_reset(void)
{
    if (!lock()) {
        return ESP_ERR_INVALID_STATE;
    }

    nvs_handle_t handle;
    esp_err_t ret = nvs_open(NAMESPACE, NVS_READWRITE, &handle);

    if (ret == ESP_OK) {
        ret = nvs_erase_key(handle, KEY);

        if (ret == ESP_ERR_NVS_NOT_FOUND) {
            ret = ESP_OK;
        }
        if (ret == ESP_OK) {
            ret = nvs_commit(handle);
        }

        nvs_close(handle);
    }

    if (ret == ESP_OK) {
        settings_get_defaults(&current);
        store_status = SETTINGS_STORE_EMPTY;
    } else {
        ESP_LOGE(TAG, "Reset failed: %s", esp_err_to_name(ret));
    }

    unlock();
    return ret;
}

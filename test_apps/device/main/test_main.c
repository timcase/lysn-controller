/*
 * The board restarts between stages, through device_restart(), so that
 * each one sees what the next boot loads from flash.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_event.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs.h"
#include "device.h"
#include "settings.h"

#define CHECK(condition)                                          \
    do {                                                          \
        if (!(condition)) {                                       \
            printf("FAIL line %d: %s\n", __LINE__, #condition);   \
            abort();                                              \
        }                                                         \
        checks++;                                                 \
    } while (0)

#define STALE_SSID "stale-driver-net"

static int checks;
static bool fail_erase;
static bool fail_commit;
static bool fail_restore;

esp_err_t __real_nvs_erase_key(nvs_handle_t handle, const char *key);
esp_err_t __real_nvs_commit(nvs_handle_t handle);
esp_err_t __real_esp_wifi_restore(void);

esp_err_t __wrap_nvs_erase_key(nvs_handle_t handle, const char *key)
{
    return fail_erase ? ESP_FAIL : __real_nvs_erase_key(handle, key);
}

esp_err_t __wrap_nvs_commit(nvs_handle_t handle)
{
    return fail_commit ? ESP_FAIL : __real_nvs_commit(handle);
}

esp_err_t __wrap_esp_wifi_restore(void)
{
    return fail_restore ? ESP_FAIL : __real_esp_wifi_restore();
}

/* Every field differs from its default */
static void custom_values(settings_t *out)
{
    memset(out, 0, sizeof(*out));
    strcpy(out->wifi_ssid, "test-net");
    strcpy(out->wifi_password, "test-password");
    strcpy(out->azuracast_url, "https://radio.example.test");
    strcpy(out->lms_url, "http://lms.example.test:9000");
    strcpy(out->lms_player_id, "00:11:22:33:44:55");
    out->brightness = 40;
    out->sleep_timeout_s = 300;
}

/* Field by field, so that a new field can't be overlooked silently */
static bool same(const settings_t *a, const settings_t *b)
{
    _Static_assert(sizeof(settings_t) == 552, "compare the new field");

    return strcmp(a->wifi_ssid, b->wifi_ssid) == 0 &&
           strcmp(a->wifi_password, b->wifi_password) == 0 &&
           strcmp(a->azuracast_url, b->azuracast_url) == 0 &&
           strcmp(a->lms_url, b->lms_url) == 0 &&
           strcmp(a->lms_player_id, b->lms_player_id) == 0 &&
           a->brightness == b->brightness &&
           a->sleep_timeout_s == b->sleep_timeout_s;
}

static bool current_is(const settings_t *expected)
{
    static settings_t now;
    return settings_get(&now) == ESP_OK && same(&now, expected);
}

static void save(const settings_t *v)
{
    CHECK(settings_set_wifi(v->wifi_ssid, v->wifi_password) == ESP_OK);
    CHECK(settings_set_azuracast_url(v->azuracast_url) == ESP_OK);
    CHECK(settings_set_lms_url(v->lms_url) == ESP_OK);
    CHECK(settings_set_lms_player_id(v->lms_player_id) == ESP_OK);
    CHECK(settings_set_brightness(v->brightness) == ESP_OK);
    CHECK(settings_set_sleep_timeout(v->sleep_timeout_s) == ESP_OK);
    CHECK(settings_save() == ESP_OK);
}

static size_t blob_size(void)
{
    nvs_handle_t handle;
    size_t size = 0;

    if (nvs_open("settings", NVS_READONLY, &handle) != ESP_OK) {
        return 0;
    }
    if (nvs_get_blob(handle, "config", NULL, &size) != ESP_OK) {
        size = 0;
    }
    nvs_close(handle);
    return size;
}

static uint8_t get_u8(const char *space)
{
    nvs_handle_t handle;
    uint8_t value = 0;

    if (nvs_open(space, NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "value", &value);
        nvs_close(handle);
    }
    return value;
}

static void set_u8(const char *space, uint8_t value)
{
    nvs_handle_t handle;
    CHECK(nvs_open(space, NVS_READWRITE, &handle) == ESP_OK);
    CHECK(nvs_set_u8(handle, "value", value) == ESP_OK);
    CHECK(nvs_commit(handle) == ESP_OK);
    nvs_close(handle);
}

static bool driver_network_is(const char *ssid)
{
    static wifi_config_t config;

    CHECK(esp_wifi_get_config(WIFI_IF_STA, &config) == ESP_OK);
    return strncmp((const char *)config.sta.ssid, ssid,
                   sizeof(config.sta.ssid)) == 0;
}

/* Leave a network in the driver's own flash storage, as old code did */
static void store_driver_network(void)
{
    wifi_config_t config = {0};

    strcpy((char *)config.sta.ssid, STALE_SSID);
    strcpy((char *)config.sta.password, "stale-password");
    CHECK(esp_wifi_set_storage(WIFI_STORAGE_FLASH) == ESP_OK);
    CHECK(esp_wifi_set_mode(WIFI_MODE_STA) == ESP_OK);
    CHECK(esp_wifi_set_config(WIFI_IF_STA, &config) == ESP_OK);
}

static void restart_into(uint8_t stage)
{
    set_u8("testctl", stage);
    printf("stage passed (%d checks), %u stack bytes spare\n", checks,
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
    CHECK(device_restart());
    /* It must wait, so that a message can be read */
    vTaskDelay(pdMS_TO_TICKS(1000));
    printf("still running after 1 s\n");
    vTaskDelay(pdMS_TO_TICKS(3000));
    CHECK(!"device_restart() did not restart");
}

void app_main(void)
{
    static settings_t defaults;
    static settings_t custom;
    wifi_init_config_t init = WIFI_INIT_CONFIG_DEFAULT();

    CHECK(settings_init() == ESP_OK);
    CHECK(esp_event_loop_create_default() == ESP_OK);
    CHECK(esp_wifi_init(&init) == ESP_OK);
    settings_get_defaults(&defaults);
    custom_values(&custom);

    uint8_t stage = get_u8("testctl");
    printf("stage %d, reset reason %d\n", stage, esp_reset_reason());

    switch (stage) {
    case 0: /* failures change nothing that matters and can be retried */
        save(&custom);
        set_u8("unrelated", 42);
        store_driver_network();

        /* While held, neither restart nor reset does anything */
        device_hold();
        device_hold();
        device_release();
        CHECK(device_held());
        CHECK(!device_restart());
        CHECK(device_factory_reset() == ESP_ERR_INVALID_STATE);
        CHECK(current_is(&custom));
        CHECK(blob_size() > 0);
        CHECK(driver_network_is(STALE_SSID));
        device_release();
        CHECK(!device_held());

        fail_erase = true;
        CHECK(device_factory_reset() != ESP_OK);
        fail_erase = false;
        CHECK(current_is(&custom));
        CHECK(blob_size() > 0);
        CHECK(driver_network_is(STALE_SSID));

        fail_commit = true;
        CHECK(device_factory_reset() != ESP_OK);
        fail_commit = false;
        CHECK(current_is(&custom));
        CHECK(driver_network_is(STALE_SSID));

        fail_restore = true;
        CHECK(device_factory_reset() != ESP_OK);
        fail_restore = false;
        CHECK(current_is(&defaults));
        CHECK(device_factory_reset() == ESP_OK);

        save(&custom);
        store_driver_network();
        restart_into(1);
        break;

    case 1: /* a restart preserves everything; then reset */
        CHECK(esp_reset_reason() == ESP_RST_SW);
        CHECK(current_is(&custom));
        CHECK(get_u8("unrelated") == 42);
        CHECK(driver_network_is(STALE_SSID));
        CHECK(device_factory_reset() == ESP_OK);
        CHECK(current_is(&defaults));
        restart_into(2);
        break;

    default: /* the next boot consumes the defaults */
        CHECK(esp_reset_reason() == ESP_RST_SW);
        CHECK(settings_store_status() == SETTINGS_STORE_EMPTY);
        CHECK(current_is(&defaults));
        CHECK(blob_size() == 0);
        CHECK(!driver_network_is(STALE_SSID));
        CHECK(driver_network_is(""));
        CHECK(get_u8("unrelated") == 42);
        set_u8("testctl", 0);
        printf("ALL TESTS PASSED (%d checks in last stage)\n", checks);
    }
}

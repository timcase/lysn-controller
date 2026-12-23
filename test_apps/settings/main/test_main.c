/*
 * The board restarts between stages so that each one sees what
 * settings_init() loads from flash.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "esp_attr.h"
#include "esp_partition.h"
#include "esp_random.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "settings.h"

#define CHECK(condition)                                          \
    do {                                                          \
        if (!(condition)) {                                       \
            printf("FAIL line %d: %s\n", __LINE__, #condition);   \
            abort();                                              \
        }                                                         \
        checks++;                                                 \
    } while (0)

#define GARBAGE_MAGIC 0x6a7ba6e1

/* Mirrors the private layout in settings.c */
typedef struct {
    uint32_t version;
    settings_t values;
} stored_t;

static int checks;
static RTC_NOINIT_ATTR uint32_t garbage_stage;
static SemaphoreHandle_t done;

static void custom_values(settings_t *out)
{
    memset(out, 0, sizeof(*out));
    strcpy(out->wifi_ssid, "test-net");
    strcpy(out->wifi_password, "test-password");
    strcpy(out->azuracast_url, "https://radio.example.test");
    strcpy(out->lms_url, "http://[fe80::1]:9000/lms");
    strcpy(out->lms_player_id, "00:11:22:33:44:55");
    out->brightness = 40;
    out->sleep_timeout_s = 300;
}

static bool same(const settings_t *a, const settings_t *b)
{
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

/* Size of the stored blob, or 0 if there is none */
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

static void write_blob(const void *data, size_t size)
{
    nvs_handle_t handle;
    CHECK(nvs_open("settings", NVS_READWRITE, &handle) == ESP_OK);
    CHECK(nvs_set_blob(handle, "config", data, size) == ESP_OK);
    CHECK(nvs_commit(handle) == ESP_OK);
    nvs_close(handle);
}

static void next_stage(uint8_t stage)
{
    nvs_handle_t handle;
    CHECK(nvs_open("testctl", NVS_READWRITE, &handle) == ESP_OK);
    CHECK(nvs_set_u8(handle, "stage", stage) == ESP_OK);
    CHECK(nvs_commit(handle) == ESP_OK);
    nvs_close(handle);
    printf("stage passed (%d checks), %u stack bytes spare\n", checks,
           (unsigned)uxTaskGetStackHighWaterMark(NULL));
    esp_restart();
}

static uint8_t read_stage(void)
{
    nvs_handle_t handle;
    uint8_t stage = 0;

    if (nvs_open("testctl", NVS_READONLY, &handle) == ESP_OK) {
        nvs_get_u8(handle, "stage", &stage);
        nvs_close(handle);
    }
    return stage;
}

/* A string of the given length, repeating one character */
static const char *repeat(char c, size_t length)
{
    static char buffer[512];
    memset(buffer, c, length);
    buffer[length] = '\0';
    return buffer;
}

static void test_validation(void)
{
    static const char *good_urls[] = {
        "http://a", "https://radio.lysn.bar", "http://hancock.lan:9000",
        "http://10.0.0.2:65535/path", "http://[::1]:80",
    };
    static const char *bad_urls[] = {
        "", "radio.lysn.bar", "ftp://host", "http://", "http://:80",
        "http://host:", "http://host:0", "http://host:65536",
        "http://host:80x", "http://host/", "http://user:pw@host",
        "http://host?q=1", "http://host#f", "http://ho st",
        "http://[::1", "http://[]", "http://host\n",
    };
    static const char *bad_ids[] = {"a b", "a\"b", "a\\b", "a\n"};
    static settings_t before;

    CHECK(settings_get(&before) == ESP_OK);

    for (size_t i = 0; i < sizeof(bad_urls) / sizeof(*bad_urls); i++) {
        CHECK(settings_set_lms_url(bad_urls[i]) == ESP_ERR_INVALID_ARG);
        CHECK(settings_set_azuracast_url(bad_urls[i]) ==
              ESP_ERR_INVALID_ARG);
    }
    for (size_t i = 0; i < sizeof(bad_ids) / sizeof(*bad_ids); i++) {
        CHECK(settings_set_lms_player_id(bad_ids[i]) ==
              ESP_ERR_INVALID_ARG);
    }

    char url[256];
    snprintf(url, sizeof(url), "http://%s", repeat('a', 185));
    CHECK(strlen(url) == SETTINGS_URL_SIZE);
    CHECK(settings_set_lms_url(url) == ESP_ERR_INVALID_ARG);

    CHECK(settings_set_wifi("", "password1") != ESP_OK);
    CHECK(settings_set_wifi(repeat('s', 33), "password1") != ESP_OK);
    CHECK(settings_set_wifi("bad\n", "password1") != ESP_OK);
    CHECK(settings_set_wifi("net", "short77") != ESP_OK);
    CHECK(settings_set_wifi("net", repeat('g', 64)) != ESP_OK);
    CHECK(settings_set_wifi("net", repeat('a', 65)) != ESP_OK);
    CHECK(settings_set_wifi("net", "tab\tpassword") != ESP_OK);
    CHECK(settings_set_wifi(NULL, "password1") != ESP_OK);
    CHECK(settings_set_wifi("net", NULL) != ESP_OK);
    CHECK(settings_set_lms_url(NULL) != ESP_OK);
    CHECK(settings_set_lms_player_id(repeat('1', 64)) != ESP_OK);
    CHECK(settings_set_brightness(0) != ESP_OK);
    CHECK(settings_set_brightness(101) != ESP_OK);
    CHECK(settings_set_sleep_timeout(9) != ESP_OK);
    CHECK(settings_set_sleep_timeout(86401) != ESP_OK);
    CHECK(current_is(&before));

    for (size_t i = 0; i < sizeof(good_urls) / sizeof(*good_urls); i++) {
        const char *good = good_urls[i];
        bool https = strncmp(good, "https://", 8) == 0;

        CHECK(settings_set_azuracast_url(good) == ESP_OK);
        CHECK(settings_set_lms_url(good) ==
              (https ? ESP_ERR_INVALID_ARG : ESP_OK));
    }
    CHECK(settings_set_wifi(repeat('s', 32), "") == ESP_OK);
    CHECK(settings_set_wifi("Caf\xc3\xa9", "8chars!!") == ESP_OK);
    CHECK(settings_set_wifi("net", repeat('a', 63)) == ESP_OK);
    CHECK(settings_set_wifi("net", repeat('f', 64)) == ESP_OK);
    CHECK(settings_set_lms_player_id(repeat('1', 63)) == ESP_OK);
    CHECK(settings_set_lms_player_id("") == ESP_OK);
    CHECK(settings_set_brightness(1) == ESP_OK);
    CHECK(settings_set_brightness(100) == ESP_OK);
    CHECK(settings_set_sleep_timeout(0) == ESP_OK);
    CHECK(settings_set_sleep_timeout(10) == ESP_OK);
    CHECK(settings_set_sleep_timeout(86400) == ESP_OK);
}

static void set_all(const settings_t *v)
{
    CHECK(settings_set_wifi(v->wifi_ssid, v->wifi_password) == ESP_OK);
    CHECK(settings_set_azuracast_url(v->azuracast_url) == ESP_OK);
    CHECK(settings_set_lms_url(v->lms_url) == ESP_OK);
    CHECK(settings_set_lms_player_id(v->lms_player_id) == ESP_OK);
    CHECK(settings_set_brightness(v->brightness) == ESP_OK);
    CHECK(settings_set_sleep_timeout(v->sleep_timeout_s) == ESP_OK);
}

static void writer(void *arg)
{
    const char *ssid = arg;
    const char *password = ssid[0] == 'A' ? "aaaaaaaa" : "bbbbbbbb";

    for (int i = 0; i < 20000; i++) {
        if (settings_set_wifi(ssid, password) != ESP_OK ||
            (i % 2000 == 0 && settings_save() != ESP_OK)) {
            abort();
        }
    }
    xSemaphoreGive(done);
    vTaskDelete(NULL);
}

/* Readers must never see one writer's SSID with the other's password */
static void test_threads(void)
{
    done = xSemaphoreCreateCounting(2, 0);
    CHECK(settings_set_wifi("AAAA", "aaaaaaaa") == ESP_OK);
    CHECK(xTaskCreatePinnedToCore(writer, "a", 4096, "AAAA", 1, NULL,
                                  0) == pdPASS);
    CHECK(xTaskCreatePinnedToCore(writer, "b", 4096, "BBBB", 1, NULL,
                                  1) == pdPASS);

    int finished = 0;
    int reads = 0;
    int torn = 0;

    while (finished < 2) {
        static settings_t now;
        if (settings_get(&now) != ESP_OK ||
            (now.wifi_ssid[0] == 'A') != (now.wifi_password[0] == 'a')) {
            torn++;
        }
        if (++reads % 100 == 0) {
            vTaskDelay(1);
        }
        finished += xSemaphoreTake(done, 0) == pdTRUE;
    }

    printf("concurrent reads: %d, torn: %d\n", reads, torn);
    CHECK(torn == 0);
}

/* Overwrite the whole NVS partition with random bytes */
static void corrupt_partition(void)
{
    const esp_partition_t *nvs = esp_partition_find_first(
        ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, NULL);
    static uint8_t noise[4096];

    CHECK(nvs != NULL && nvs->address == 0x410000);
    CHECK(nvs_flash_deinit() == ESP_OK);
    CHECK(esp_partition_erase_range(nvs, 0, nvs->size) == ESP_OK);

    for (size_t at = 0; at < nvs->size; at += sizeof(noise)) {
        esp_fill_random(noise, sizeof(noise));
        CHECK(esp_partition_write(nvs, at, noise, sizeof(noise)) ==
              ESP_OK);
    }
}

void app_main(void)
{
    static settings_t defaults;
    static settings_t custom;
    static settings_t expected;
    static stored_t stored = {.version = SETTINGS_SCHEMA_VERSION};

    CHECK(settings_get(&custom) == ESP_ERR_INVALID_STATE);
    CHECK(settings_save() == ESP_ERR_INVALID_STATE);
    CHECK(settings_init() == ESP_OK);
    CHECK(settings_init() == ESP_OK);
    settings_get_defaults(&defaults);
    custom_values(&custom);

    if (garbage_stage == GARBAGE_MAGIC &&
        esp_reset_reason() == ESP_RST_SW) {

        garbage_stage = 0;
        printf("stage: corrupted partition\n");
        CHECK(current_is(&defaults));
        set_all(&custom);
        CHECK(settings_save() == ESP_OK);
        CHECK(nvs_flash_erase() == ESP_OK);
        printf("ALL TESTS PASSED (%d checks in last stage)\n", checks);
        return;
    }

    uint8_t stage = read_stage();
    settings_store_t status = settings_store_status();
    printf("stage %d, store status %d\n", stage, status);

    switch (stage) {
    case 0: /* first initialization */
        CHECK(status == SETTINGS_STORE_EMPTY);
        CHECK(current_is(&defaults));
        CHECK(settings_validate(&defaults) == 0);
        CHECK(strcmp(defaults.azuracast_url,
                     "https://radio.lysn.bar") == 0);
        CHECK(strcmp(defaults.lms_url, "http://hancock.lan:9000") == 0);
        CHECK(defaults.lms_player_id[0] == '\0');
        CHECK(defaults.brightness == 100);
        CHECK(defaults.sleep_timeout_s == 0);
        CHECK(blob_size() == 0);
        test_validation();
        set_all(&custom);
        CHECK(settings_save() == ESP_OK);
        CHECK(blob_size() == sizeof(stored_t));
        next_stage(1);
        break;

    case 1: /* persistence, then reset */
        CHECK(status == SETTINGS_STORE_LOADED);
        CHECK(current_is(&custom));
        CHECK(settings_reset() == ESP_OK);
        CHECK(current_is(&defaults));
        CHECK(blob_size() == 0);
        CHECK(settings_reset() == ESP_OK);
        set_all(&custom); /* deliberately not saved */
        next_stage(2);
        break;

    case 2: /* reset persisted, unsaved changes did not */
        CHECK(status == SETTINGS_STORE_EMPTY);
        CHECK(current_is(&defaults));
        test_threads();

        stored.values = custom;
        strcpy(stored.values.lms_url, "https://lms.example.test");
        stored.values.brightness = 0;
        write_blob(&stored, sizeof(stored));
        next_stage(3);
        break;

    case 3: { /* invalid fields repaired, others kept */
        expected = custom;
        strcpy(expected.lms_url, defaults.lms_url);
        expected.brightness = defaults.brightness;
        CHECK(status == SETTINGS_STORE_REPAIRED);
        CHECK(current_is(&expected));

        /* unterminated SSID also resets its password */
        stored.values = custom;
        memset(stored.values.wifi_ssid, 'x',
               sizeof(stored.values.wifi_ssid));
        write_blob(&stored, sizeof(stored));
        next_stage(4);
        break;
    }

    case 4: {
        expected = custom;
        strcpy(expected.wifi_ssid, defaults.wifi_ssid);
        strcpy(expected.wifi_password, defaults.wifi_password);
        CHECK(status == SETTINGS_STORE_REPAIRED);
        CHECK(current_is(&expected));

        stored.values = custom;
        write_blob(&stored, sizeof(stored) / 2);
        next_stage(5);
        break;
    }

    case 5: /* truncated blob */
        CHECK(status == SETTINGS_STORE_CORRUPT);
        CHECK(current_is(&defaults));
        stored.version = 0;
        stored.values = custom;
        write_blob(&stored, sizeof(stored));
        next_stage(6);
        break;

    case 6: { /* unknown old version; then a larger, newer one */
        CHECK(status == SETTINGS_STORE_CORRUPT);
        CHECK(current_is(&defaults));
        static uint8_t newer[900];
        uint32_t version = SETTINGS_SCHEMA_VERSION + 1;
        memcpy(newer, &version, sizeof(version));
        write_blob(newer, sizeof(newer));
        next_stage(7);
        break;
    }

    case 7: /* newer firmware's data survives until reset */
        CHECK(status == SETTINGS_STORE_NEWER);
        CHECK(current_is(&defaults));
        CHECK(settings_save() == ESP_ERR_INVALID_VERSION);
        CHECK(blob_size() == 900);
        CHECK(settings_reset() == ESP_OK);
        CHECK(settings_save() == ESP_OK);

        nvs_handle_t handle;
        CHECK(nvs_open("settings", NVS_READWRITE, &handle) == ESP_OK);
        CHECK(nvs_erase_key(handle, "config") == ESP_OK);
        CHECK(nvs_set_str(handle, "config", "wrong type") == ESP_OK);
        CHECK(nvs_commit(handle) == ESP_OK);
        nvs_close(handle);
        next_stage(8);
        break;

    default: /* wrong NVS type; then random bytes everywhere */
        CHECK(status == SETTINGS_STORE_EMPTY);
        CHECK(current_is(&defaults));
        set_all(&custom);
        CHECK(settings_save() == ESP_OK);
        CHECK(blob_size() == sizeof(stored_t));
        corrupt_partition();
        garbage_stage = GARBAGE_MAGIC;
        printf("stage passed (%d checks), restarting\n", checks);
        esp_restart();
    }
}

#include "firmware_update.h"
#include "device.h"
#include "settings.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

#include "esp_app_desc.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_https_ota.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "mbedtls/sha256.h"

#define MANIFEST_CAPACITY 2048
#define NETWORK_TIMEOUT_MS 15000
/* Bounds a server that trickles data without ever timing out */
#define DOWNLOAD_LIMIT_US (10LL * 60 * 1000000)

static const char *TAG = "lysn_update";

static atomic_flag busy = ATOMIC_FLAG_INIT;

const char *firmware_result_name(firmware_result_t result)
{
    static const char *const names[] = {
        "ok", "up to date", "busy", "running image unconfirmed",
        "network error", "bad manifest", "incompatible", "too large",
        "previously rolled back", "settings can't be preserved",
        "download failed", "invalid image",
    };

    return (unsigned)result < sizeof(names) / sizeof(names[0])
        ? names[result] : "unknown";
}

static void set_tls(esp_http_client_config_t *config, const char *ca_pem)
{
    if (ca_pem != NULL) {
        config->cert_pem = ca_pem;
    } else {
        config->crt_bundle_attach = esp_crt_bundle_attach;
    }

    config->timeout_ms = NETWORK_TIMEOUT_MS;
}

/* Read a whole 200 response of at most capacity bytes */
static int fetch(const firmware_source_t *source, char *buffer,
                 int capacity)
{
    if (source->manifest_url == NULL ||
        strncmp(source->manifest_url, "https://", 8) != 0) {
        return -1;
    }

    /* Redirects are not followed, so it can't be sent to plain HTTP */
    esp_http_client_config_t config = {
        .url = source->manifest_url,
        .disable_auto_redirect = true,
    };
    set_tls(&config, source->ca_pem);

    esp_http_client_handle_t client = esp_http_client_init(&config);
    int length = -1;

    if (client == NULL) {
        return -1;
    }

    if (esp_http_client_open(client, 0) == ESP_OK &&
        esp_http_client_fetch_headers(client) >= 0 &&
        esp_http_client_get_status_code(client) == 200) {

        length = esp_http_client_read_response(client, buffer, capacity);

        /* A full buffer means the response may have been cut off */
        if (length >= capacity ||
            !esp_http_client_is_complete_data_received(client)) {
            length = -1;
        }
    }

    esp_http_client_cleanup(client);
    return length;
}

/* Everything about a release that can be judged before downloading it */
static firmware_result_t assess(const update_manifest_t *release)
{
    const esp_app_desc_t *running = esp_app_get_description();
    int order;

    if (!update_version_compare(release->version, running->version,
                                &order)) {
        ESP_LOGE(TAG, "Running version %s can't be compared",
                 running->version);
        return FIRMWARE_INCOMPATIBLE;
    }
    if (order <= 0) {
        return FIRMWARE_UP_TO_DATE;
    }

    /* Older firmware couldn't read the settings saved by this one */
    if (release->settings_schema < SETTINGS_SCHEMA_VERSION) {
        return FIRMWARE_INCOMPATIBLE;
    }

    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);

    if (slot == NULL || release->size > slot->size) {
        return FIRMWARE_TOO_LARGE;
    }

    const esp_partition_t *failed = esp_ota_get_last_invalid_partition();
    esp_app_desc_t description;

    if (failed != NULL &&
        esp_ota_get_partition_description(failed, &description) == ESP_OK &&
        strncmp(description.version, release->version,
                sizeof(description.version)) == 0) {
        return FIRMWARE_ROLLED_BACK;
    }

    return FIRMWARE_OK;
}

firmware_result_t firmware_update_check(const firmware_source_t *source,
                                        update_manifest_t *out)
{
    if (atomic_flag_test_and_set(&busy)) {
        return FIRMWARE_BUSY;
    }

    firmware_result_t result = FIRMWARE_NETWORK;
    char *buffer = heap_caps_malloc(MANIFEST_CAPACITY, MALLOC_CAP_SPIRAM);
    int length = buffer == NULL
        ? -1 : fetch(source, buffer, MANIFEST_CAPACITY);

    if (length >= 0) {
        switch (update_manifest_parse(buffer, length, out)) {
            case MANIFEST_OK:
                result = assess(out);
                break;
            case MANIFEST_INCOMPATIBLE:
            case MANIFEST_UNSUPPORTED:
                result = FIRMWARE_INCOMPATIBLE;
                break;
            default:
                result = FIRMWARE_BAD_MANIFEST;
                break;
        }
    }

    free(buffer);
    atomic_flag_clear(&busy);
    return result;
}

/*
 * A new image has no compiled Wi-Fi credentials, so anything that exists
 * only as a compiled default must be in NVS before switching to it.
 */
static bool preserve_settings(void)
{
    settings_store_t status = settings_store_status();

    if (status == SETTINGS_STORE_LOADED) {
        return true;
    }

    /* Don't overwrite stored data that couldn't be fully understood */
    if (status != SETTINGS_STORE_EMPTY) {
        return false;
    }

    settings_t *settings = malloc(sizeof(*settings));
    bool valid = settings != NULL && settings_get(settings) == ESP_OK &&
                 settings_validate(settings) == 0;

    if (settings != NULL) {
        memset(settings, 0, sizeof(*settings));
        free(settings);
    }

    if (!valid || settings_save() != ESP_OK) {
        return false;
    }

    ESP_LOGI(TAG, "Saved the current settings before updating");
    return true;
}

/* Hash what was actually written to the slot */
static bool digest_matches(const update_manifest_t *release)
{
    const esp_partition_t *slot = esp_ota_get_next_update_partition(NULL);
    uint8_t block[512];
    uint8_t digest[UPDATE_SHA256_SIZE];
    mbedtls_sha256_context context;
    bool ok;

    mbedtls_sha256_init(&context);
    ok = mbedtls_sha256_starts(&context, 0) == 0;

    for (uint32_t at = 0; ok && at < release->size; at += sizeof(block)) {
        uint32_t length = release->size - at;

        if (length > sizeof(block)) {
            length = sizeof(block);
        }

        ok = esp_partition_read(slot, at, block, length) == ESP_OK &&
             mbedtls_sha256_update(&context, block, length) == 0;
    }

    ok = ok && mbedtls_sha256_finish(&context, digest) == 0 &&
         memcmp(digest, release->sha256, sizeof(digest)) == 0;
    mbedtls_sha256_free(&context);
    return ok;
}

/* The version inside the image is signed; the manifest's is not */
static firmware_result_t check_header(esp_https_ota_handle_t ota,
                                      const update_manifest_t *release)
{
    esp_app_desc_t image;

    if (esp_https_ota_get_img_desc(ota, &image) != ESP_OK) {
        return FIRMWARE_INVALID_IMAGE;
    }

    if (strncmp(image.project_name, UPDATE_PROJECT,
                sizeof(image.project_name)) != 0 ||
        strncmp(image.version, release->version,
                sizeof(image.version)) != 0) {
        return FIRMWARE_INCOMPATIBLE;
    }

    if (esp_https_ota_get_image_size(ota) != (int)release->size) {
        return FIRMWARE_INVALID_IMAGE;
    }

    return FIRMWARE_OK;
}

static void report(const firmware_source_t *source,
                   firmware_phase_t phase, int percent)
{
    if (source->progress != NULL) {
        source->progress(phase, percent, source->context);
    }
}

static firmware_result_t download(const firmware_source_t *source,
                                  const update_manifest_t *release)
{
    esp_http_client_config_t http = {
        .url = release->url,
        .keep_alive_enable = true,
        .buffer_size = 4096,
        /* GitHub redirects to a signed URL of about 900 bytes */
        .buffer_size_tx = 2048,
    };
    set_tls(&http, source->ca_pem);

    const esp_https_ota_config_t config = { .http_config = &http };
    esp_https_ota_handle_t ota = NULL;
    esp_err_t err = esp_https_ota_begin(&config, &ota);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Unable to start: %s", esp_err_to_name(err));
        return FIRMWARE_DOWNLOAD;
    }

    firmware_result_t result = check_header(ota, release);
    int64_t deadline = esp_timer_get_time() + DOWNLOAD_LIMIT_US;
    int reported = 0;

    report(source, FIRMWARE_DOWNLOADING, 0);

    while (result == FIRMWARE_OK) {
        err = esp_https_ota_perform(ota);

        int received = esp_https_ota_get_image_len_read(ota);

        if (received * 10LL / release->size > reported) {
            reported = received * 10LL / release->size;
            ESP_LOGI(TAG, "Downloaded %d%%", reported * 10);
        }

        report(source, FIRMWARE_DOWNLOADING,
               received * 100LL / release->size);

        if (err != ESP_ERR_HTTPS_OTA_IN_PROGRESS) {
            break;
        }
        if (esp_timer_get_time() > deadline) {
            result = FIRMWARE_DOWNLOAD;
        }
    }

    if (result == FIRMWARE_OK) {
        report(source, FIRMWARE_VERIFYING, 100);

        if (err == ESP_ERR_OTA_VALIDATE_FAILED ||
            err == ESP_ERR_INVALID_VERSION) {
            result = FIRMWARE_INVALID_IMAGE;
        } else if (err != ESP_OK ||
                   !esp_https_ota_is_complete_data_received(ota) ||
                   esp_https_ota_get_image_len_read(ota) !=
                       (int)release->size) {
            result = FIRMWARE_DOWNLOAD;
        } else if (!digest_matches(release)) {
            result = FIRMWARE_INVALID_IMAGE;
        }
    }

    if (result != FIRMWARE_OK) {
        esp_https_ota_abort(ota);
        return result;
    }

    /* Verifies the signature, then selects the new slot */
    err = esp_https_ota_finish(ota);

    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Rejected: %s", esp_err_to_name(err));
        return FIRMWARE_INVALID_IMAGE;
    }

    return FIRMWARE_OK;
}

firmware_result_t firmware_update_install(const firmware_source_t *source,
                                          const update_manifest_t *release)
{
    if (atomic_flag_test_and_set(&busy)) {
        return FIRMWARE_BUSY;
    }

    esp_ota_img_states_t state;
    firmware_result_t result;

    device_hold();

    /* Writing now would destroy the image to roll back to */
    if (esp_ota_get_state_partition(esp_ota_get_running_partition(),
                                    &state) == ESP_OK &&
        state == ESP_OTA_IMG_PENDING_VERIFY) {
        result = FIRMWARE_UNCONFIRMED;
    } else {
        result = assess(release);
    }

    if (result == FIRMWARE_OK && !preserve_settings()) {
        result = FIRMWARE_SETTINGS;
    }
    if (result == FIRMWARE_OK) {
        result = download(source, release);
    }

    ESP_LOGI(TAG, "Install %s: %s", release->version,
             firmware_result_name(result));

    if (result != FIRMWARE_OK) {
        device_release();
    }

    atomic_flag_clear(&busy);
    return result;
}

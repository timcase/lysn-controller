#include "update_service.h"
#include "device.h"
#include "wifi.h"

#include <stdio.h>
#include <string.h>

#include "esp_log.h"
#include "esp_ota_ops.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "nvs.h"
#include "sdkconfig.h"

/* TLS and flash writes: about 4 KB is used */
#define STACK_SIZE 8192
#define PRIORITY 3
/* Not the settings namespace: a factory reset leaves it alone */
#define NAMESPACE "update"
#define SEEN_KEY "seen"

static const char *TAG = "lysn_service";

#if CONFIG_LYSN_OTA_TEST_HOOK
extern const char test_ca[] asm("_binary_test_ca_pem_start");
#define CA_PEM test_ca
static char manifest_url[UPDATE_URL_SIZE] = CONFIG_LYSN_UPDATE_MANIFEST_URL;
#else
#define CA_PEM NULL /* the public CA bundle */
static const char manifest_url[] = CONFIG_LYSN_UPDATE_MANIFEST_URL;
#endif

static SemaphoreHandle_t mutex;
static update_status_t status;    /* guarded by the mutex */
static bool busy;                 /* likewise: a worker is running */
static update_manifest_t release; /* owned by the worker */

static void lock(void)
{
    xSemaphoreTake(mutex, portMAX_DELAY);
}

static void unlock(void)
{
    xSemaphoreGive(mutex);
}

/* End a worker's job */
static void finish(update_state_t state, firmware_result_t result)
{
    lock();
    status.state = state;
    status.result = result;
    busy = false;
    unlock();
}

static void progress(firmware_phase_t phase, int percent, void *context)
{
    lock();
    status.state = phase == FIRMWARE_VERIFYING
        ? UPDATE_VERIFYING : UPDATE_DOWNLOADING;
    status.percent = percent;
    unlock();
}

static firmware_source_t source(void)
{
    return (firmware_source_t){
        .manifest_url = manifest_url,
        .ca_pem = CA_PEM,
        .progress = progress,
    };
}

static void check_task(void *arg)
{
    const firmware_source_t from = source();
    firmware_result_t result = wifi_is_connected()
        ? firmware_update_check(&from, &release) : FIRMWARE_NETWORK;

    ESP_LOGI(TAG, "Check: %s", firmware_result_name(result));

    if (result == FIRMWARE_OK) {
        lock();
        strcpy(status.version, release.version);
        unlock();
        finish(UPDATE_AVAILABLE, result);
    } else if (result == FIRMWARE_UP_TO_DATE) {
        finish(UPDATE_UP_TO_DATE, result);
    } else {
        finish(UPDATE_CHECK_FAILED, result);
    }

    vTaskDelete(NULL);
}

static bool already_seen(const char *version)
{
    char seen[UPDATE_VERSION_SIZE] = "";
    size_t size = sizeof(seen);
    nvs_handle_t handle;

    if (nvs_open(NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }

    esp_err_t err = nvs_get_str(handle, SEEN_KEY, seen, &size);

    nvs_close(handle);
    return err == ESP_OK && strcmp(seen, version) == 0;
}

/* Store the acknowledged version, or with NULL forget it */
static void remember(const char *version)
{
    nvs_handle_t handle;

    if (nvs_open(NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }

    esp_err_t err = version != NULL
        ? nvs_set_str(handle, SEEN_KEY, version)
        : nvs_erase_key(handle, SEEN_KEY);

    if (err == ESP_OK) {
        nvs_commit(handle);
    }

    nvs_close(handle);
}

static void install_task(void *arg)
{
    const firmware_source_t from = source();

    /* A new attempt, so a repeat failure is worth reporting again */
    remember(NULL);

    firmware_result_t result = wifi_is_connected()
        ? firmware_update_install(&from, &release) : FIRMWARE_NETWORK;

    if (result != FIRMWARE_OK) {
        finish(UPDATE_INSTALL_FAILED, result);
    } else {
        /* Stays busy: nothing else may start before the restart */
        lock();
        status.state = UPDATE_RESTARTING;
        unlock();

        if (!device_restart_for_update()) {
            finish(UPDATE_RESTART_FAILED, result);
        }
    }

    vTaskDelete(NULL);
}

/*
 * Which version, if any, the bootloader gave up on. Verifying that slot
 * reads the whole image, so this runs on a task.
 */
static void rollback_task(void *arg)
{
    const esp_partition_t *failed = esp_ota_get_last_invalid_partition();
    esp_app_desc_t description;

    if (failed != NULL &&
        esp_ota_get_partition_description(failed, &description) == ESP_OK) {
        char version[UPDATE_VERSION_SIZE];

        strlcpy(version, description.version, sizeof(version));

        bool unseen = !already_seen(version);

        lock();
        strcpy(status.rolled_back, version);
        status.rollback_unseen = unseen;
        unlock();
        ESP_LOGW(TAG, "Version %s was rolled back", version);
    }

    vTaskDelete(NULL);
}

static bool spawn(TaskFunction_t task, const char *name)
{
    /* Core 0, away from the LVGL task */
    return xTaskCreatePinnedToCore(task, name, STACK_SIZE, NULL, PRIORITY,
                                   NULL, 0) == pdPASS;
}

/*
 * Claim the one worker if the current state allows it, then start it.
 * The state changes before the task exists, so a second request made
 * meanwhile is refused.
 */
static bool start(TaskFunction_t task, update_state_t running,
                  bool (*allowed)(update_state_t))
{
    lock();

    if (busy || !allowed(status.state)) {
        unlock();
        return false;
    }

    busy = true;
    status.state = running;
    status.percent = 0;
    unlock();

    if (spawn(task, "update")) {
        return true;
    }

    ESP_LOGE(TAG, "Unable to create the update task");
    finish(running == UPDATE_CHECKING
               ? UPDATE_CHECK_FAILED : UPDATE_INSTALL_FAILED,
           FIRMWARE_BUSY);
    return false;
}

static bool can_check(update_state_t state)
{
    return state != UPDATE_RESTART_FAILED;
}

static bool can_install(update_state_t state)
{
    return state == UPDATE_AVAILABLE;
}

bool update_service_configured(void)
{
    return manifest_url[0] != '\0';
}

bool update_service_check(void)
{
    return update_service_configured() &&
        start(check_task, UPDATE_CHECKING, can_check);
}

bool update_service_install(void)
{
    return start(install_task, UPDATE_DOWNLOADING, can_install);
}

bool update_service_busy(void)
{
    lock();
    bool result = busy;
    unlock();
    return result;
}

void update_service_get(update_status_t *out)
{
    lock();
    *out = status;
    unlock();
}

void update_service_dismiss_rollback(void)
{
    update_status_t now;

    update_service_get(&now);
    remember(now.rolled_back);

    lock();
    status.rollback_unseen = false;
    unlock();
}

#if CONFIG_LYSN_OTA_TEST_HOOK
void update_service_set_url(const char *url)
{
    lock();

    if (!busy) {
        strlcpy(manifest_url, url, sizeof(manifest_url));
        status.state = UPDATE_IDLE;
    }

    unlock();
}
#endif

bool update_service_init(void)
{
    mutex = xSemaphoreCreateMutex();

    if (mutex == NULL) {
        return false;
    }

    /* Only the notice depends on this, so failing isn't fatal */
    if (!spawn(rollback_task, "rollback")) {
        ESP_LOGW(TAG, "Unable to look for a rolled back version");
    }

    return true;
}

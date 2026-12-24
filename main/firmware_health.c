#include "firmware_health.h"
#include "device.h"
#include "lvgl_port.h"
#include "settings.h"

#include <stdatomic.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "lvgl.h"

#define DEADLINE_US (90LL * 1000000)
#define HEALTHY_SECONDS 30
/* Normal low point is about 38 KB */
#define MIN_INTERNAL_FREE (16 * 1024)

static const char *TAG = "lysn_health";

static bool pending;
static esp_timer_handle_t deadline;
static atomic_uint heartbeat;

static void roll_back(const char *reason)
{
    ESP_LOGE(TAG, "Rolling back: %s", reason);

    esp_err_t err = esp_ota_mark_app_invalid_rollback_and_reboot();

    /* Only reached if there is nothing to return to */
    ESP_LOGE(TAG, "Rollback failed: %s", esp_err_to_name(err));
}

static void deadline_cb(void *arg)
{
    roll_back("not healthy in time");
}

static void beat(lv_timer_t *timer)
{
    atomic_fetch_add(&heartbeat, 1);
}

/* Restarting from core 1 can hang, so this task runs on core 0 */
static void health_task(void *arg)
{
    bool services_ok = arg != NULL;
    unsigned seen = atomic_load(&heartbeat);
    int healthy = 0;

    if (!services_ok) {
        roll_back("a service failed to start");
    }

    while (healthy < HEALTHY_SECONDS) {
        vTaskDelay(pdMS_TO_TICKS(1000));

        unsigned now = atomic_load(&heartbeat);
        settings_store_t store = settings_store_status();
        bool ok = services_ok && now != seen &&
            (store == SETTINGS_STORE_LOADED ||
             store == SETTINGS_STORE_EMPTY) &&
            heap_caps_get_free_size(MALLOC_CAP_INTERNAL |
                MALLOC_CAP_8BIT) >= MIN_INTERNAL_FREE;

        seen = now;
        healthy = ok ? healthy + 1 : 0;
    }

    esp_timer_stop(deadline);

    esp_err_t err = esp_ota_mark_app_valid_cancel_rollback();

    if (err == ESP_OK) {
        device_release();
        ESP_LOGI(TAG, "New firmware accepted");
    } else {
        ESP_LOGE(TAG, "Unable to accept: %s", esp_err_to_name(err));
    }

    vTaskDelete(NULL);
}

void firmware_health_begin(void)
{
    esp_ota_img_states_t state;

    pending = esp_ota_get_state_partition(esp_ota_get_running_partition(),
                                          &state) == ESP_OK &&
              state == ESP_OTA_IMG_PENDING_VERIFY;

    if (!pending) {
        return;
    }

    ESP_LOGW(TAG, "First boot of new firmware");
    device_hold();

    const esp_timer_create_args_t args = {
        .callback = deadline_cb,
        .name = "ota_deadline",
    };

    ESP_ERROR_CHECK(esp_timer_create(&args, &deadline));
    ESP_ERROR_CHECK(esp_timer_start_once(deadline, DEADLINE_US));
}

void firmware_health_start(bool services_ok)
{
    if (!pending) {
        return;
    }

    if (lvgl_port_lock(-1)) {
        lv_timer_create(beat, 200, NULL);
        lvgl_port_unlock();
    }

    BaseType_t created = xTaskCreatePinnedToCore(health_task, "health",
        4096, services_ok ? (void *)1 : NULL, 3, NULL, 0);

    /* Without it, the deadline rolls the image back */
    if (created != pdPASS) {
        ESP_LOGE(TAG, "Unable to create the health task");
    }
}

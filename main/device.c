#include "device.h"

#include "esp_log.h"
#include "esp_system.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "settings.h"

#define RESTART_DELAY_MS 1500
#define RESTART_STACK_SIZE 4096
#define RESTART_CORE 0

static const char *TAG = "lysn_device";

/*
 * Restarting from the LVGL task, on core 1, often hung until the RTC
 * watchdog reset the chip, so restart from a task on core 0.
 */
static void restart_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(RESTART_DELAY_MS));
    esp_restart();
}

bool device_restart(void)
{
    return xTaskCreatePinnedToCore(restart_task, "restart",
                                   RESTART_STACK_SIZE, NULL, 5, NULL,
                                   RESTART_CORE) == pdPASS;
}

esp_err_t device_factory_reset(void)
{
    /*
     * Settings first: restoring the driver drops the network it is
     * using, which would be wrong if the settings then stayed.
     */
    esp_err_t ret = settings_reset();

    if (ret == ESP_OK) {
        ret = esp_wifi_restore();
    }

    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "Factory reset done");
    } else {
        ESP_LOGE(TAG, "Factory reset failed: %s", esp_err_to_name(ret));
    }

    return ret;
}

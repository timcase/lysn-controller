#include "waveshare_rgb_lcd_port.h"
#include "wifi.h"
#include "azuracast.h"
#include "lms.h"
#include "ui.h"
#include "artwork.h"
#include "settings.h"
#include "firmware_health.h"
#include "update_test_hook.h"
#include "update_service.h"
#include "display.h"
#include "esp_err.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdlib.h>

void app_main(void)
{
    firmware_health_begin();
    ESP_ERROR_CHECK(settings_init());

    waveshare_esp32_s3_rgb_lcd_init();

    wifi_init();
    bool services_ok = azuracast_init();
    services_ok &= lms_init();
    services_ok &= artwork_init();
    services_ok &= update_service_init();
#if CONFIG_LYSN_OTA_TEST_FAULT_HANG
    vTaskSuspend(NULL);
#endif

#if CONFIG_LYSN_OTA_TEST_HOOK
    update_test_hook_touch(); /* before display_init, to sit beneath it */
#endif
    display_init();
    ui_init();

#if CONFIG_LYSN_OTA_TEST_HOOK
    services_ok &= update_test_hook_start();
#endif

#if CONFIG_LYSN_OTA_TEST_FAULT_CRASH
    abort();
#elif CONFIG_LYSN_OTA_TEST_FAULT_UNHEALTHY
    services_ok = false;
#endif

    firmware_health_start(services_ok);
}

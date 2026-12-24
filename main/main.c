#include "waveshare_rgb_lcd_port.h"
#include "wifi.h"
#include "azuracast.h"
#include "lms.h"
#include "ui.h"
#include "artwork.h"
#include "settings.h"
#include "display.h"
#include "esp_err.h"

void app_main(void)
{
    ESP_ERROR_CHECK(settings_init());

    waveshare_esp32_s3_rgb_lcd_init();

    wifi_init();
    azuracast_init();
    lms_init();
    artwork_init();
    display_init();
    ui_init();
}

#include "waveshare_rgb_lcd_port.h"
#include "wifi.h"
#include "azuracast.h"
#include "lms.h"
#include "ui.h"

void app_main(void)
{
    waveshare_esp32_s3_rgb_lcd_init();

    wifi_init();
    azuracast_init();
    lms_init();
    ui_init();
}

#include "waveshare_rgb_lcd_port.h"
#include "wifi.h"
#include "azuracast.h"

void app_main(void)
{
    waveshare_esp32_s3_rgb_lcd_init();

    if (lvgl_port_lock(-1)) {
        lv_obj_t *label = lv_label_create(lv_scr_act());

        lv_label_set_text(label, "LYSN");
        lv_obj_center(label);

        lvgl_port_unlock();
    }

    wifi_init();
    azuracast_init();
}

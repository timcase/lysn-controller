#include "ui.h"
#include "azuracast.h"
#include "waveshare_rgb_lcd_port.h"

static lv_obj_t *loading_label;

static void catalog_timer_cb(lv_timer_t *timer)
{
    if (!azuracast_catalog_ready()) {
        return;
    }

    lv_timer_del(timer);
    lv_obj_del(loading_label);

    lv_obj_t *list = lv_list_create(lv_scr_act());

    lv_obj_set_size(list, 360, 440);
    lv_obj_align(list, LV_ALIGN_LEFT_MID, 20, 0);

    lv_list_add_text(list, "Stations");

    for (size_t i = 0; i < azuracast_station_count(); i++) {
        const azuracast_station_t *station =
            azuracast_station_at(i);

        lv_list_add_btn(list, NULL, station->name);
    }
}

void ui_init(void)
{
    if (lvgl_port_lock(-1)) {
        loading_label = lv_label_create(lv_scr_act());

        lv_label_set_text(loading_label, "Loading stations...");
        lv_obj_center(loading_label);

        lv_timer_create(catalog_timer_cb, 250, NULL);

        lvgl_port_unlock();
    }
}

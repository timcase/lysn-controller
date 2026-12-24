/*
 * TEST ONLY. Commands on the USB console, one per line:
 *   ota <manifest url>   check, install and restart
 *   status               version, slot, settings and memory
 *   sleep <seconds>      save a display sleep timeout
 *   reboot
 *   url <manifest url>   point the on-screen check elsewhere
 *   tap <x> <y>          touch the screen there
 *   shot [top]           dump the screen, or the overlay layer
 *   ui check|install     what the update service would be asked twice
 * Settings values that could be secret are never printed.
 */
#include "update_test_hook.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "device.h"
#include "firmware_update.h"
#include "settings.h"
#include "update_service.h"
#include "wifi.h"

#include "driver/usb_serial_jtag.h"
#include "driver/usb_serial_jtag_vfs.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "esp_ota_ops.h"
#include "lvgl.h"
#include "lvgl_port.h"
#include "mbedtls/base64.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

extern const char test_ca[] asm("_binary_test_ca_pem_start");

static size_t low_internal = SIZE_MAX;
static volatile unsigned failed_allocations;

static void on_failed(size_t size, uint32_t caps, const char *function)
{
    failed_allocations++;
}

static void sample(void *arg)
{
    size_t free_now = heap_caps_get_free_size(MALLOC_CAP_INTERNAL |
                                              MALLOC_CAP_8BIT);

    if (free_now < low_internal) {
        low_internal = free_now;
    }
}

static void status(void)
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    esp_ota_img_states_t state = -1;
    static settings_t settings;

    esp_ota_get_state_partition(running, &state);
    settings_get(&settings);
    printf("TEST version=%s slot=%s state=%d wifi=%d store=%d sleep=%u\n",
           esp_app_get_description()->version, running->label, (int)state,
           wifi_is_connected(), (int)settings_store_status(),
           (unsigned)settings.sleep_timeout_s);
    memset(&settings, 0, sizeof(settings));

    printf("TEST heap free=%u low=%u failed=%u psram=%u\n",
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL |
                                             MALLOC_CAP_8BIT),
           (unsigned)low_internal, failed_allocations,
           (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));

#if CONFIG_FREERTOS_USE_TRACE_FACILITY
    static TaskStatus_t tasks[40];
    UBaseType_t count = uxTaskGetSystemState(tasks, 40, NULL);

    for (UBaseType_t i = 0; i < count; i++) {
        printf("TEST stack %s=%u\n", tasks[i].pcTaskName,
               (unsigned)tasks[i].usStackHighWaterMark);
    }
#endif
}

static void update(const char *url)
{
    const firmware_source_t source = {
        .manifest_url = url,
        .ca_pem = test_ca,
    };
    static update_manifest_t release;
    firmware_result_t result = firmware_update_check(&source, &release);

    printf("TEST check=%s\n", firmware_result_name(result));

    if (result != FIRMWARE_OK) {
        return;
    }

    result = firmware_update_install(&source, &release);
    printf("TEST install=%s\n", firmware_result_name(result));
    status();

    if (result == FIRMWARE_OK) {
        device_restart_for_update();
    }
}

static void (*touch_read)(lv_indev_drv_t *drv, lv_indev_data_t *data);
/* Counted in reads, so that a busy LVGL task can't miss a tap */
static volatile int tap_reads;
static lv_point_t tap_at;

static void tap_read(lv_indev_drv_t *drv, lv_indev_data_t *data)
{
    static bool touched;

    touch_read(drv, data);

    bool real = data->state == LV_INDEV_STATE_PRESSED;

    if (real && !touched) {
        printf("TEST real touch %d %d\n", data->point.x, data->point.y);
    }
    touched = real;

    if (tap_reads > 0) {
        tap_reads--;
        data->point = tap_at;
        data->state = LV_INDEV_STATE_PRESSED;
    }
}

void update_test_hook_touch(void)
{
    if (!lvgl_port_lock(-1)) {
        return;
    }

    lv_indev_t *touch = lv_indev_get_next(NULL);

    if (touch != NULL) {
        touch_read = touch->driver->read_cb;
        touch->driver->read_cb = tap_read;
    }

    lvgl_port_unlock();
}

/* Run-length encoded RGB565 (count, pixel), as base64 lines */
static void shot(bool top)
{
    size_t size = 800 * 480 * sizeof(lv_color_t);
    lv_color_t *pixels = heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
    lv_img_dsc_t image;
    lv_res_t taken = LV_RES_INV;

    if (pixels != NULL && lvgl_port_lock(-1)) {
        lv_obj_t *what = lv_scr_act();

        if (top) {
            what = lv_obj_get_child(lv_layer_top(), 0);
        }
        if (what != NULL) {
            taken = lv_snapshot_take_to_buf(what, LV_IMG_CF_TRUE_COLOR,
                                            &image, pixels, size);
        }

        lvgl_port_unlock();
    }

    if (taken != LV_RES_OK) {
        printf("TEST shot=none\n");
        free(pixels);
        return;
    }

    size_t count = image.header.w * image.header.h;
    static uint16_t runs[96];
    static unsigned char text[264];
    size_t used = 0;
    size_t length;

    for (size_t i = 0; i < count;) {
        uint16_t run = 1;

        while (i + run < count && run < UINT16_MAX &&
               pixels[i + run].full == pixels[i].full) {
            run++;
        }

        runs[used++] = run;
        runs[used++] = pixels[i].full;
        i += run;

        if (used == 96 || i == count) {
            mbedtls_base64_encode(text, sizeof(text), &length,
                (const unsigned char *)runs, used * 2);
            printf("SHOT %s\n", text);
            used = 0;
            /* Let the USB console drain */
            vTaskDelay(1);
        }
    }

    printf("TEST shot=%dx%d\n", image.header.w, image.header.h);
    free(pixels);
}

static void run(char *line)
{
    if (strncmp(line, "ota ", 4) == 0) {
        update(line + 4);
    } else if (strcmp(line, "status") == 0) {
        status();
    } else if (strncmp(line, "sleep ", 6) == 0) {
        esp_err_t err = settings_set_sleep_timeout(atoi(line + 6));

        if (err == ESP_OK) {
            err = settings_save();
        }
        printf("TEST sleep=%s\n", esp_err_to_name(err));
    } else if (strncmp(line, "url ", 4) == 0) {
        update_service_set_url(line + 4);
    } else if (strncmp(line, "tap ", 4) == 0) {
        int x;
        int y;

        if (sscanf(line + 4, "%d %d", &x, &y) == 2) {
            tap_at = (lv_point_t){ .x = x, .y = y };
            tap_reads = 4;
        }
    } else if (strncmp(line, "shot", 4) == 0) {
        shot(strstr(line, "top") != NULL);
    } else if (strcmp(line, "ui check") == 0) {
        bool first = update_service_check();
        bool second = update_service_check();

        printf("TEST concurrent=%d,%d install=%d\n", first, second,
               update_service_install());
    } else if (strcmp(line, "ui guard") == 0) {
        printf("TEST held=%d restart=%d reset=%s\n", device_held(),
               device_held() ? device_restart() : -1,
               device_held()
                   ? esp_err_to_name(device_factory_reset()) : "-");
    } else if (strcmp(line, "reboot") == 0) {
        device_restart();
    }
}

static void console_task(void *arg)
{
    static char line[300];
    size_t length = 0;
    char c;

    for (;;) {
        if (usb_serial_jtag_read_bytes(&c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (c == '\n' || c == '\r') {
            line[length] = '\0';
            length = 0;
            run(line);
        } else if (length < sizeof(line) - 1) {
            line[length++] = c;
        }
    }
}

bool update_test_hook_start(void)
{
    usb_serial_jtag_driver_config_t config =
        USB_SERIAL_JTAG_DRIVER_CONFIG_DEFAULT();
    const esp_timer_create_args_t args = {
        .callback = sample,
        .name = "test_heap",
    };
    esp_timer_handle_t timer;

    heap_caps_register_failed_alloc_callback(on_failed);

    if (usb_serial_jtag_driver_install(&config) != ESP_OK) {
        return false;
    }
    /* Block, rather than drop output, when a screenshot fills the buffer */
    usb_serial_jtag_vfs_use_driver();

    return esp_timer_create(&args, &timer) == ESP_OK &&
        esp_timer_start_periodic(timer, 2000) == ESP_OK &&
        xTaskCreatePinnedToCore(console_task, "console", 8192, NULL, 3,
                                NULL, 0) == pdPASS;
}

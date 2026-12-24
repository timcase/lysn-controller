set(test_srcs "")
if(CONFIG_LYSN_OTA_TEST_HOOK)
    set(test_srcs "update_test_hook.c")
endif()

idf_component_register(
    SRCS
        ${test_srcs}
        "update_manifest.c"
        "firmware_update.c"
        "firmware_health.c"
        "update_service.c"
        "ui_update.c"
        "waveshare_rgb_lcd_port.c"
        "lvgl_port.c"
        "main.c"
        "display.c"
        "settings.c"
        "device.c"
        "wifi.c"
        "azuracast.c"
        "ui.c"
        "ui_components.c"
        "ui_settings.c"
        "ui_config_editor.c"
        "ui_text_entry.c"
        "ui_player_picker.c"
        "ui_wifi_picker.c"
        "lms.c"
        "artwork.c"
        "inter_bold_28.c"
        "inter_semibold_26.c"
        "inter_medium_22.c"
        "inter_medium_18.c"
        "inter_regular_16.c"
        "inter_regular_14.c"
        "inter_semibold_12.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_wifi
        esp_rom
        esp_event
        esp_netif
        nvs_flash
        esp_app_format
        esp_http_client
        mbedtls
        json
        app_update
        esp_https_ota
        esp_timer
        esp_driver_usb_serial_jtag
        lvgl__lvgl
        espressif__esp_lcd_touch_gt911
)

idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE -Wno-format)

# lv_font_conv output defaults to "lvgl/lvgl.h", which ESP-IDF doesn't expose
target_compile_definitions(
    ${COMPONENT_LIB} PRIVATE LV_LVGL_H_INCLUDE_SIMPLE
)

if(CONFIG_LYSN_OTA_TEST_HOOK)
    get_filename_component(test_ca "${CONFIG_LYSN_OTA_TEST_CA}" ABSOLUTE
        BASE_DIR "${PROJECT_DIR}")
    target_add_binary_data(${COMPONENT_LIB} "${test_ca}" TEXT
        RENAME_TO test_ca_pem)
endif()

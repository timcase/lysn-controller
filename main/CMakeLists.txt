idf_component_register(
    SRCS
        "waveshare_rgb_lcd_port.c"
        "lvgl_port.c"
        "main.c"
        "wifi.c"
        "azuracast.c"
        "ui.c"
        "lms.c"
        "artwork.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES
        esp_wifi
        esp_rom
        esp_event
        esp_netif
        nvs_flash
        esp_http_client
        mbedtls
        json
)

idf_component_get_property(lvgl_lib lvgl__lvgl COMPONENT_LIB)
target_compile_options(${lvgl_lib} PRIVATE -Wno-format)

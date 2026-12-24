idf_component_register(
    SRCS "test_main.c" "../../../main/settings.c" "../../../main/device.c"
    INCLUDE_DIRS "../../../main"
    PRIV_REQUIRES nvs_flash esp_system esp_wifi esp_event
)

# Let the test make these fail
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=nvs_erase_key"
    "-Wl,--wrap=nvs_commit"
    "-Wl,--wrap=esp_wifi_restore")

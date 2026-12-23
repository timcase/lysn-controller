idf_component_register(
    SRCS "test_main.c" "../../../main/settings.c"
    INCLUDE_DIRS "../../../main"
    PRIV_REQUIRES nvs_flash esp_partition esp_system
)

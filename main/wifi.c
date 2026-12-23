#include "wifi.h"
#include "settings.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

static const char *TAG = "lysn_wifi";
static _Atomic uint32_t connection_generation = 0;

#define WIFI_CONNECTED_BIT BIT0

static EventGroupHandle_t wifi_event_group;

static void wifi_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
    if (event_base == WIFI_EVENT &&
        event_id == WIFI_EVENT_STA_START) {

        ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_NONE));
        esp_wifi_connect();

    } else if (event_base == WIFI_EVENT &&
               event_id == WIFI_EVENT_STA_DISCONNECTED) {

        xEventGroupClearBits(wifi_event_group, WIFI_CONNECTED_BIT);
        atomic_fetch_add(&connection_generation, 1);

        ESP_LOGW(TAG, "Disconnected, reconnecting");
        esp_wifi_connect();

    } else if (event_base == IP_EVENT &&
               event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event = event_data;

        ESP_LOGI(TAG, "Connected: " IPSTR,
                 IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

/*
 * The driver's fields need no terminator when full, so a 32 byte SSID or
 * 64 digit key must not be truncated to make room for one.
 */
static void load_credentials(wifi_config_t *config)
{
    static settings_t settings;

    ESP_ERROR_CHECK(settings_get(&settings));

    memcpy(config->sta.ssid, settings.wifi_ssid,
           strnlen(settings.wifi_ssid, sizeof(config->sta.ssid)));
    memcpy(config->sta.password, settings.wifi_password,
           strnlen(settings.wifi_password,
                   sizeof(config->sta.password)));

    /* Don't keep a second copy of the password around */
    memset(&settings, 0, sizeof(settings));
}

void wifi_init(void)
{
    wifi_event_group = xEventGroupCreate();
    configASSERT(wifi_event_group != NULL);
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    esp_netif_create_default_wifi_sta();

    /* The driver logs the SSID at info level */
    esp_log_level_set("wifi", ESP_LOG_WARN);

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&init_config));

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT,
        ESP_EVENT_ANY_ID,
        wifi_event_handler,
        NULL));

    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT,
        IP_EVENT_STA_GOT_IP,
        wifi_event_handler,
        NULL));

    wifi_config_t wifi_config = {0};

    load_credentials(&wifi_config);

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    ESP_ERROR_CHECK(esp_wifi_start());
}

void wifi_wait_connected(void)
{
    xEventGroupWaitBits(
        wifi_event_group,
        WIFI_CONNECTED_BIT,
        pdFALSE,
        pdTRUE,
        portMAX_DELAY
    );
}

bool wifi_is_connected(void)
{
  return (xEventGroupGetBits(wifi_event_group) & WIFI_CONNECTED_BIT) != 0;
}

uint32_t wifi_connection_generation(void)
{
  return atomic_load(&connection_generation);
}

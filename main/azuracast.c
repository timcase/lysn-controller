#include "azuracast.h"
#include "wifi.h"

#include <string.h>
#include <stdlib.h>
#include <stdatomic.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "cJSON.h"

#define AZURACAST_URL "https://radio.lysn.bar/api/nowplaying"
#define RESPONSE_CAPACITY (128 * 1024)

static const char *TAG = "lysn_azuracast";

static azuracast_station_t stations[AZURACAST_MAX_STATIONS];
static size_t station_count = 0;
static atomic_bool catalog_ready = false;

typedef struct {
    char *data;
    size_t length;
    bool overflow;
} response_t;

static esp_err_t http_event_handler(esp_http_client_event_t *event)
{
    response_t *response = event->user_data;

    if (event->event_id == HTTP_EVENT_ON_DATA) {
        if (response->overflow ||
            response->length + event->data_len >= RESPONSE_CAPACITY) {
            response->overflow = true;
            return ESP_FAIL;
        }

        memcpy(response->data + response->length,
               event->data,
               event->data_len);

        response->length += event->data_len;
        response->data[response->length] = '\0';
    }

    return ESP_OK;
}

static void parse_stations(const char *json)
{
    cJSON *root = cJSON_Parse(json);

    if (!cJSON_IsArray(root)) {
        ESP_LOGE(TAG, "Invalid station catalog");
        cJSON_Delete(root);
        return;
    }

    station_count = 0;

    cJSON *entry;

    cJSON_ArrayForEach(entry, root) {
        if (station_count >= AZURACAST_MAX_STATIONS) {
            ESP_LOGW(TAG, "Station capacity reached");
            break;
        }

        cJSON *station = cJSON_GetObjectItemCaseSensitive(entry, "station");

        cJSON *id = cJSON_GetObjectItemCaseSensitive(station, "id");
        cJSON *name = cJSON_GetObjectItemCaseSensitive(station, "name");
        cJSON *shortcode = cJSON_GetObjectItemCaseSensitive(station, "shortcode");
        cJSON *url = cJSON_GetObjectItemCaseSensitive(station, "listen_url");

        if (!cJSON_IsNumber(id) ||
            !cJSON_IsString(name) ||
            !cJSON_IsString(shortcode) ||
            !cJSON_IsString(url)) {
            continue;
        }

        azuracast_station_t *item = &stations[station_count];

        if (strlen(name->valuestring) >= sizeof(item->name) ||
            strlen(shortcode->valuestring) >= sizeof(item->shortcode) ||
            strlen(url->valuestring) >= sizeof(item->listen_url)) {
            ESP_LOGW(TAG, "Station fields exceed capacity");
            continue;
        }

        item->id = id->valueint;

        strlcpy(item->name, name->valuestring, sizeof(item->name));
        strlcpy(item->shortcode, shortcode->valuestring, sizeof(item->shortcode));
        strlcpy(item->listen_url, url->valuestring, sizeof(item->listen_url));

        station_count++;

        ESP_LOGI(TAG, "[%d] %s: %s",
                 item->id,
                 item->name,
                 item->listen_url);
    }

    cJSON_Delete(root);

    ESP_LOGI(TAG, "Loaded %zu stations", station_count);
    atomic_store(&catalog_ready, true);
}

static void azuracast_task(void *arg)
{
    wifi_wait_connected();

    response_t response = {
        .data = heap_caps_malloc(
            RESPONSE_CAPACITY,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT),
        .length = 0,
        .overflow = false,
    };

    if (response.data == NULL) {
        ESP_LOGE(TAG, "Unable to allocate response buffer");
        vTaskDelete(NULL);
        return;
    }

    response.data[0] = '\0';

    esp_http_client_config_t config = {
        .url = AZURACAST_URL,
        .event_handler = http_event_handler,
        .user_data = &response,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
    };

    esp_http_client_handle_t client = esp_http_client_init(&config);

    if (client != NULL) {
        ESP_LOGI(TAG, "Fetching station catalog");

        esp_err_t err = esp_http_client_perform(client);

        if (response.overflow) {
            ESP_LOGE(TAG, "Response exceeds buffer capacity");
        } else if (err != ESP_OK) {
            ESP_LOGE(TAG, "Request failed: %s", esp_err_to_name(err));
        } else if (esp_http_client_get_status_code(client) != 200) {
            ESP_LOGE(TAG, "HTTP status: %d",
                     esp_http_client_get_status_code(client));
        } else {
            ESP_LOGI(TAG, "Received %zu bytes", response.length);
            parse_stations(response.data);
        }

        esp_http_client_cleanup(client);
    } else {
        ESP_LOGE(TAG, "Unable to initialize HTTP client");
    }

    free(response.data);
    vTaskDelete(NULL);
}

void azuracast_init(void)
{
    if (xTaskCreate(
        azuracast_task,
        "azuracast",
        8192,
        NULL,
        5,
        NULL) != pdPASS) {

        ESP_LOGE(TAG, "Unable to create AzuraCast task");
    }
}

size_t azuracast_station_count(void)
{
    return station_count;
}

const azuracast_station_t *azuracast_station_at(size_t index)
{
    if (index >= station_count) {
        return NULL;
    }

    return &stations[index];
}

bool azuracast_catalog_ready(void)
{
    return atomic_load(&catalog_ready);
}

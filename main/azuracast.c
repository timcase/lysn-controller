#include "azuracast.h"
#include "artwork.h"
#include "endpoint.h"
#include "settings.h"
#include "wifi.h"

#include <string.h>
#include <stdlib.h>
#include <stdatomic.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"


#define NOW_PLAYING_PATH "/api/nowplaying"
#define RESPONSE_CAPACITY (128 * 1024)

static const char *TAG = "lysn_azuracast";

/* Set once by azuracast_init(), before the task starts */
static char now_playing_url[SETTINGS_URL_SIZE + sizeof(NOW_PLAYING_PATH)];

static azuracast_station_t stations[AZURACAST_MAX_STATIONS];
static size_t station_count = 0;
static atomic_bool catalog_ready = false;

#define AZURACAST_POLL_MS 10000

/*
 * The latest request's result and the Wi-Fi connection it was made on,
 * packed so that they are read together.
 */
static _Atomic uint32_t server_result = AZURACAST_SERVER_CHECKING;

static SemaphoreHandle_t now_playing_mutex;

static azuracast_now_playing_t
    now_playing_cache[AZURACAST_MAX_STATIONS];

static size_t now_playing_count = 0;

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

static void copy_json_string(
    cJSON *object,
    const char *key,
    char *destination,
    size_t capacity)
{
    cJSON *value =
        cJSON_GetObjectItemCaseSensitive(object, key);

    if (cJSON_IsString(value)) {
        strlcpy(destination, value->valuestring, capacity);
    } else {
        destination[0] = '\0';
    }
}

static int get_json_int(cJSON *object, const char *key)
{
    cJSON *value =
        cJSON_GetObjectItemCaseSensitive(object, key);

    return cJSON_IsNumber(value) ? value->valueint : 0;
}

static bool parse_now_playing(const char *json)
{
    cJSON *root = cJSON_Parse(json);

    if (!cJSON_IsArray(root)) {
        ESP_LOGE(TAG, "Invalid now-playing response");
        cJSON_Delete(root);
        return false;
    }

    azuracast_now_playing_t *snapshot = heap_caps_calloc(
        AZURACAST_MAX_STATIONS,
        sizeof(azuracast_now_playing_t),
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
    );

    if (snapshot == NULL) {
        ESP_LOGE(TAG, "Unable to allocate metadata snapshot");
        cJSON_Delete(root);
        return true;
    }

    size_t count = 0;
    cJSON *entry;

    cJSON_ArrayForEach(entry, root) {
        if (count >= AZURACAST_MAX_STATIONS) {
            break;
        }

        cJSON *station =
            cJSON_GetObjectItemCaseSensitive(entry, "station");

        cJSON *np =
            cJSON_GetObjectItemCaseSensitive(entry, "now_playing");

        cJSON *song =
            cJSON_GetObjectItemCaseSensitive(np, "song");

        int station_id = get_json_int(station, "id");

        if (station_id <= 0 || !cJSON_IsObject(song)) {
            continue;
        }

        azuracast_now_playing_t *item = &snapshot[count];

        item->station_id = station_id;

        copy_json_string(song, "artist",
                         item->artist, sizeof(item->artist));

        copy_json_string(song, "title",
                         item->title, sizeof(item->title));

        copy_json_string(song, "album",
                         item->album, sizeof(item->album));

        copy_json_string(song, "art",
                         item->art_url, sizeof(item->art_url));

        item->duration = get_json_int(np, "duration");
        item->elapsed = get_json_int(np, "elapsed");
        item->remaining = get_json_int(np, "remaining");
        item->fetched_at_us = esp_timer_get_time();

        count++;
    }

    cJSON_Delete(root);

    xSemaphoreTake(now_playing_mutex, portMAX_DELAY);

    memcpy(now_playing_cache, snapshot,
           count * sizeof(azuracast_now_playing_t));

    now_playing_count = count;

    xSemaphoreGive(now_playing_mutex);

    for (size_t i = 0; i < count; i++) {
        artwork_prefetch(snapshot[i].art_url);
    }

    free(snapshot);
    return true;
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

    if (station_count == 0) {
        ESP_LOGW(TAG, "Station catalog is empty");
        return;
    }

    ESP_LOGI(TAG, "Loaded %zu stations", station_count);
    atomic_store(&catalog_ready, true);
}

static void set_server_result(uint32_t generation, bool available)
{
    azuracast_server_t status = available
        ? AZURACAST_SERVER_AVAILABLE
        : AZURACAST_SERVER_UNAVAILABLE;

    atomic_store(&server_result, generation << 2 | status);
}

static void azuracast_task(void *arg)
{
    response_t response = {
        .data = heap_caps_malloc(
            RESPONSE_CAPACITY,
            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
        ),
    };

    if (response.data == NULL) {
        ESP_LOGE(TAG, "Unable to allocate response buffer");
        vTaskDelete(NULL);
        return;
    }

    esp_http_client_config_t config = {
        .url = now_playing_url,
        .event_handler = http_event_handler,
        .user_data = &response,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .timeout_ms = 15000,
    };

    esp_http_client_handle_t client = NULL;

    while (true) {
        wifi_wait_connected();

        response.length = 0;
        response.overflow = false;
        response.data[0] = '\0';

        if (client == NULL) {
            client = esp_http_client_init(&config);
        }

        uint32_t generation = wifi_connection_generation();
        bool available = false;

        if (client != NULL) {
            int64_t started_at = esp_timer_get_time();

            esp_err_t err = esp_http_client_perform(client);

            ESP_LOGI(TAG, "HTTP request took %lld ms",
                     (long long)((esp_timer_get_time() - started_at) / 1000));

            if (response.overflow) {
                ESP_LOGE(TAG, "Response exceeds buffer capacity");
            } else if (err != ESP_OK) {
                ESP_LOGE(TAG, "Request failed: %s",
                         esp_err_to_name(err));
            } else if (esp_http_client_get_status_code(client) != 200) {
                ESP_LOGE(TAG, "HTTP status: %d",
                         esp_http_client_get_status_code(client));
            } else {
                if (!azuracast_catalog_ready()) {
                    parse_stations(response.data);
                }

                available = parse_now_playing(response.data);
            }

            if (err != ESP_OK || response.overflow) {
                esp_http_client_cleanup(client);
                client = NULL;
            }
        } else {
            ESP_LOGE(TAG, "Unable to initialize HTTP client");
        }

        set_server_result(generation, available);

        vTaskDelay(pdMS_TO_TICKS(AZURACAST_POLL_MS));
    }
}

static bool load_url(void)
{
    static settings_t settings;

    esp_err_t err = settings_get(&settings);
    bool loaded = err == ESP_OK && endpoint_build(
        now_playing_url, sizeof(now_playing_url),
        settings.azuracast_url, NOW_PLAYING_PATH);

    /* The copy holds the Wi-Fi password too */
    memset(&settings, 0, sizeof(settings));

    return loaded;
}

bool azuracast_init(void)
{
    if (!load_url()) {
        ESP_LOGE(TAG, "Unable to read the server URL");
        return false;
    }

    now_playing_mutex = xSemaphoreCreateMutex();

    if (now_playing_mutex == NULL) {
        ESP_LOGE(TAG, "Unable to create now-playing mutex");
        return false;
    }

    if (xTaskCreate(
        azuracast_task,
        "azuracast",
        8192,
        NULL,
        5,
        NULL) != pdPASS) {

        ESP_LOGE(TAG, "Unable to create AzuraCast task");

        vSemaphoreDelete(now_playing_mutex);
        now_playing_mutex = NULL;
        return false;
    }

    return true;
}

azuracast_server_t azuracast_server_status(void)
{
    uint32_t result = atomic_load(&server_result);

    if (result >> 2 != (wifi_connection_generation() & 0x3fffffff)) {
        return AZURACAST_SERVER_CHECKING;
    }

    return result & 3;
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

bool azuracast_get_now_playing(
    int station_id,
    azuracast_now_playing_t *now_playing)
{
    if (now_playing == NULL || now_playing_mutex == NULL) {
        return false;
    }

    if (xSemaphoreTake(now_playing_mutex, 0) != pdTRUE) {
        return false;
    }

    bool found = false;

    for (size_t i = 0; i < now_playing_count; i++) {
        if (now_playing_cache[i].station_id == station_id) {
            *now_playing = now_playing_cache[i];
            found = true;
            break;
        }
    }

    xSemaphoreGive(now_playing_mutex);

    return found;
}

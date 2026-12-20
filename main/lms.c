#include "lms.h"
#include "wifi.h"

#include <string.h>
#include <stdatomic.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"

#define LMS_URL "http://hancock.lan:9000/jsonrpc.js"
#define RESPONSE_CAPACITY 8192

static const char *TAG = "lysn_lms";

static char player_id[64];
static atomic_bool player_ready = false;

typedef struct {
    char data[RESPONSE_CAPACITY];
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

static cJSON *lms_request(const char *body)
{
    response_t *response = calloc(1, sizeof(response_t));

    if (response == NULL) {
        ESP_LOGE(TAG, "Unable to allocate response buffer");
        return NULL;
    }

    esp_http_client_config_t config = {
        .url = LMS_URL,
        .method = HTTP_METHOD_POST,
        .event_handler = http_event_handler,
        .user_data = response,
        .timeout_ms = 5000,
    };

    esp_http_client_handle_t client =
        esp_http_client_init(&config);

    cJSON *root = NULL;

    if (client != NULL) {
        esp_http_client_set_header(
            client, "Content-Type", "application/json");

        esp_http_client_set_post_field(
            client, body, strlen(body));

        esp_err_t err = esp_http_client_perform(client);

        if (response->overflow) {
            ESP_LOGE(TAG, "Response exceeds buffer capacity");
        } else if (err != ESP_OK) {
            ESP_LOGE(TAG, "Request failed: %s",
                     esp_err_to_name(err));
        } else if (esp_http_client_get_status_code(client) != 200) {
            ESP_LOGE(TAG, "HTTP status: %d",
                     esp_http_client_get_status_code(client));
        } else {
            root = cJSON_Parse(response->data);

            if (root == NULL) {
                ESP_LOGE(TAG, "Invalid JSON response");
            }
        }

        esp_http_client_cleanup(client);
    }

    free(response);

    return root;
}

static void discover_player(void)
{
    const char *body =
        "{\"id\":1,\"method\":\"slim.request\","
        "\"params\":[\"\",[\"players\",0,100]]}";

    cJSON *root = lms_request(body);

    if (root == NULL) {
        return;
    }

    cJSON *result =
        cJSON_GetObjectItemCaseSensitive(root, "result");

    cJSON *players =
        cJSON_GetObjectItemCaseSensitive(result, "players_loop");

    cJSON *player = cJSON_GetArrayItem(players, 0);

    cJSON *id =
        cJSON_GetObjectItemCaseSensitive(player, "playerid");

    cJSON *name =
        cJSON_GetObjectItemCaseSensitive(player, "name");

    if (cJSON_IsString(id) &&
        strlen(id->valuestring) < sizeof(player_id)) {

        strlcpy(player_id, id->valuestring, sizeof(player_id));

        ESP_LOGI(TAG, "Discovered player: %s (%s)",
                 cJSON_IsString(name) ? name->valuestring : "Unknown",
                 player_id);

        atomic_store(&player_ready, true);
    } else {
        ESP_LOGW(TAG, "No player discovered");
    }

    cJSON_Delete(root);
}

static void lms_task(void *arg)
{
    wifi_wait_connected();

    ESP_LOGI(TAG, "Discovering LMS players");

    discover_player();

    vTaskDelete(NULL);
}

void lms_init(void)
{
    if (xTaskCreate(
        lms_task,
        "lms",
        8192,
        NULL,
        5,
        NULL) != pdPASS) {

        ESP_LOGE(TAG, "Unable to create LMS task");
    }
}

bool lms_player_ready(void)
{
    return atomic_load(&player_ready);
}

const char *lms_player_id(void)
{
    return lms_player_ready() ? player_id : NULL;
}

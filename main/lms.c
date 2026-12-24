#include "lms.h"
#include "endpoint.h"
#include "settings.h"
#include "wifi.h"

#include <string.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <stdio.h>

#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"

#define JSONRPC_PATH "/jsonrpc.js"
#define RESPONSE_CAPACITY 8192
/* Players per request, so that each reply fits the response buffer */
#define PLAYERS_PAGE 8

static const char *TAG = "lysn_lms";

/* Both are set by lms_init(), before the task starts */
static char jsonrpc_url[SETTINGS_URL_SIZE + sizeof(JSONRPC_PATH)];
/* A configured ID, or else filled in by discovery */
static char player_id[SETTINGS_LMS_PLAYER_ID_SIZE];
static atomic_bool player_ready = false;

#define LMS_COMMAND_QUEUE_SIZE 8
#define LMS_URL_CAPACITY 256

typedef enum {
    LMS_COMMAND_PLAY_URL,
    LMS_COMMAND_PLAY,
    LMS_COMMAND_STOP,
    LMS_COMMAND_SET_VOLUME,
    LMS_COMMAND_SET_MUTING,
    LMS_COMMAND_WAKE,  /* only ends the task's wait */
} lms_command_type_t;

typedef struct {
    lms_command_type_t type;
    char url[LMS_URL_CAPACITY];
    int volume;
    bool muted;
    uint32_t connection_generation;
} lms_command_t;

static QueueHandle_t command_queue;

#define LMS_STATUS_POLL_MS 2000

static SemaphoreHandle_t status_mutex;
static lms_status_t current_status;
static bool status_valid = false;
static int64_t status_updated_at_us = 0;
static uint32_t status_connection_generation = 0;

#define LMS_STATUS_MAX_AGE_US (6LL * 1000000)

/*
 * The catalog and the task's scratch copy of it are in PSRAM. The mutex
 * guards the catalog and the two fields after it.
 */
static SemaphoreHandle_t catalog_mutex;
static lms_catalog_t *catalog;
static lms_catalog_t *fetched;
static uint32_t catalog_answered = 0;
static uint32_t catalog_connection_generation = 0;
/* How many refreshes have been asked for */
static atomic_uint catalog_requests = 0;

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
    .url = jsonrpc_url,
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

/* Copy a name, without leaving part of a UTF-8 character at the end */
static void copy_name(char *out, size_t size, const char *name)
{
  if (strlcpy(out, name, size) < size) {
    return;
  }

  size_t end = size - 1;

  while (end > 0 && ((unsigned char)name[end] & 0xc0) == 0x80) {
    end--;
  }

  out[end] = '\0';
}

/* Players whose ID couldn't be saved or sent are left out */
static void add_player(lms_catalog_t *list, const cJSON *player)
{
  const cJSON *id =
    cJSON_GetObjectItemCaseSensitive(player, "playerid");
  const cJSON *name =
    cJSON_GetObjectItemCaseSensitive(player, "name");
  const cJSON *connected =
    cJSON_GetObjectItemCaseSensitive(player, "connected");

  if (list->count >= LMS_MAX_PLAYERS ||
      !cJSON_IsString(id) || id->valuestring[0] == '\0' ||
      !settings_valid_lms_player_id(id->valuestring)) {
    return;
  }

  lms_player_t *entry = &list->players[list->count++];

  strlcpy(entry->id, id->valuestring, sizeof(entry->id));

  if (cJSON_IsString(name)) {
    copy_name(entry->name, sizeof(entry->name), name->valuestring);
  }

  entry->connected = cJSON_IsNumber(connected) &&
    connected->valueint == 1;
}

/* Fill list from LMS, one page at a time */
static bool fetch_players(lms_catalog_t *list)
{
  int total = 0;
  int start = 0;

  memset(list, 0, sizeof(*list));

  do {
    char body[128];

    snprintf(body, sizeof(body),
        "{\"id\":1,\"method\":\"slim.request\","
        "\"params\":[\"\",[\"players\",%d,%d]]}",
        start, PLAYERS_PAGE);

    cJSON *root = lms_request(body);

    cJSON *result =
      cJSON_GetObjectItemCaseSensitive(root, "result");

    cJSON *count =
      cJSON_GetObjectItemCaseSensitive(result, "count");

    if (!cJSON_IsNumber(count)) {
      cJSON_Delete(root);
      return false;
    }

    total = count->valueint;

    cJSON *players =
      cJSON_GetObjectItemCaseSensitive(result, "players_loop");

    cJSON *player;

    cJSON_ArrayForEach(player, players) {
      add_player(list, player);
    }

    cJSON_Delete(root);
    start += PLAYERS_PAGE;
  } while (start < total && start < LMS_MAX_PLAYERS);

  list->truncated = total > LMS_MAX_PLAYERS;

  return true;
}

/*
 * Fetch and publish the catalog. Until a player is chosen, automatic
 * discovery takes the first one; after that the choice never changes.
 */
static void update_catalog(void)
{
  uint32_t request = atomic_load(&catalog_requests);
  uint32_t generation = wifi_connection_generation();
  bool ok = fetch_players(fetched);

  if (!ok) {
    memset(fetched, 0, sizeof(*fetched));
  }

  fetched->state = ok ? LMS_CATALOG_READY : LMS_CATALOG_UNAVAILABLE;

  xSemaphoreTake(catalog_mutex, portMAX_DELAY);

  bool changed = fetched->truncated != catalog->truncated ||
    fetched->count != catalog->count ||
    memcmp(fetched->players, catalog->players,
        sizeof(fetched->players)) != 0;

  fetched->revision = catalog->revision + (changed ? 1 : 0);
  *catalog = *fetched;
  catalog_answered = request;
  catalog_connection_generation = generation;

  xSemaphoreGive(catalog_mutex);

  if (lms_player_ready()) {
    return;
  }

  if (fetched->count > 0) {
    strlcpy(player_id, fetched->players[0].id, sizeof(player_id));

    ESP_LOGI(TAG, "Discovered player: %s (%s)",
        fetched->players[0].name, player_id);

    atomic_store(&player_ready, true);
  } else if (ok) {
    ESP_LOGW(TAG, "No player discovered");
  }
}

static void execute_play_url(const char *url)
{
  cJSON *request = cJSON_CreateObject();

  if (request == NULL) {
    ESP_LOGE(TAG, "Unable to allocate JSON request");
    return;
  }

  cJSON_AddNumberToObject(request, "id", 1);
  cJSON_AddStringToObject(request, "method", "slim.request");

  cJSON *params = cJSON_AddArrayToObject(request, "params");
  cJSON_AddItemToArray(params, cJSON_CreateString(player_id));

  cJSON *command = cJSON_CreateArray();
  cJSON_AddItemToArray(params, command);

  cJSON_AddItemToArray(command, cJSON_CreateString("playlist"));
  cJSON_AddItemToArray(command, cJSON_CreateString("play"));
  cJSON_AddItemToArray(command, cJSON_CreateString(url));

  char *body = cJSON_PrintUnformatted(request);

  if (body != NULL) {
    ESP_LOGI(TAG, "Playing: %s", url);

    cJSON *response = lms_request(body);

    if (response != NULL) {
      cJSON *error =
        cJSON_GetObjectItemCaseSensitive(response, "error");

      if (error != NULL && !cJSON_IsNull(error)) {
        ESP_LOGE(TAG, "LMS rejected playback command");
      } else {
        ESP_LOGI(TAG, "Playback command accepted");
      }

      cJSON_Delete(response);
    }

    cJSON_free(body);
  }

  cJSON_Delete(request);
}

static void execute_simple_command(const char *command)
{
  char body[256];

  snprintf(body, sizeof(body),
      "{\"id\":1,\"method\":\"slim.request\","
      "\"params\":[\"%s\",[\"%s\"]]}",
      player_id, command);

  cJSON *response = lms_request(body);

  if (response == NULL) {
    return;
  }

  cJSON *error =
    cJSON_GetObjectItemCaseSensitive(response, "error");

  if (error != NULL && !cJSON_IsNull(error)) {
    ESP_LOGE(TAG, "LMS rejected command: %s", command);
  } else {
    ESP_LOGI(TAG, "Command accepted: %s", command);
  }

  cJSON_Delete(response);
}

static void execute_set_volume(int volume)
{
    char body[256];

    snprintf(body, sizeof(body),
             "{\"id\":1,\"method\":\"slim.request\","
             "\"params\":[\"%s\",[\"mixer\",\"volume\",\"%d\"]]}",
             player_id, volume);

    cJSON *response = lms_request(body);

    if (response == NULL) {
        return;
    }

    cJSON *error =
        cJSON_GetObjectItemCaseSensitive(response, "error");

    if (error != NULL && !cJSON_IsNull(error)) {
        ESP_LOGE(TAG, "LMS rejected volume command");
    } else {
        ESP_LOGI(TAG, "Volume set to: %d", volume);
    }

    cJSON_Delete(response);
}

static void execute_set_muting(bool muted)
{
    char body[256];

    snprintf(body, sizeof(body),
             "{\"id\":1,\"method\":\"slim.request\","
             "\"params\":[\"%s\",[\"mixer\",\"muting\",\"%d\"]]}",
             player_id, muted ? 1 : 0);

    cJSON *response = lms_request(body);

    if (response == NULL) {
        return;
    }

    cJSON *error =
        cJSON_GetObjectItemCaseSensitive(response, "error");

    if (error != NULL && !cJSON_IsNull(error)) {
        ESP_LOGE(TAG, "LMS rejected mute command");
    } else {
        ESP_LOGI(TAG, "Mute set to: %s",
                 muted ? "on" : "off");
    }

    cJSON_Delete(response);
}

static bool query_muting(bool *muted)
{
    char body[256];

    snprintf(body, sizeof(body),
             "{\"id\":1,\"method\":\"slim.request\","
             "\"params\":[\"%s\",[\"mixer\",\"muting\",\"?\"]]}",
             player_id);

    cJSON *root = lms_request(body);

    if (root == NULL) {
        return false;
    }

    cJSON *result =
        cJSON_GetObjectItemCaseSensitive(root, "result");

    cJSON *value =
        cJSON_GetObjectItemCaseSensitive(result, "_muting");

    bool valid = cJSON_IsString(value) &&
        (strcmp(value->valuestring, "0") == 0 ||
         strcmp(value->valuestring, "1") == 0);

    if (valid) {
        *muted = strcmp(value->valuestring, "1") == 0;
    }

    cJSON_Delete(root);


    return valid;
}

static void poll_status(void)
{
  uint32_t generation = wifi_connection_generation();
  char body[256];

  snprintf(body, sizeof(body),
      "{\"id\":1,\"method\":\"slim.request\","
      "\"params\":[\"%s\",[\"status\",\"-\",1,\"tags:u\"]]}",
      player_id);

  cJSON *root = lms_request(body);

  if (root == NULL) {
    return;
  }

  cJSON *result =
    cJSON_GetObjectItemCaseSensitive(root, "result");

  if (!cJSON_IsObject(result)) {
    cJSON_Delete(root);
    return;
  }

  lms_status_t status = {
    .mode = LMS_MODE_UNKNOWN,
    .volume = -1,
  };

  cJSON *mode =
    cJSON_GetObjectItemCaseSensitive(result, "mode");

  if (cJSON_IsString(mode)) {
    if (strcmp(mode->valuestring, "play") == 0) {
      status.mode = LMS_MODE_PLAYING;
    } else if (strcmp(mode->valuestring, "stop") == 0) {
      status.mode = LMS_MODE_STOPPED;
    } else if (strcmp(mode->valuestring, "pause") == 0) {
      status.mode = LMS_MODE_PAUSED;
    }
  }

  cJSON *volume =
    cJSON_GetObjectItemCaseSensitive(result, "mixer volume");

  if (cJSON_IsNumber(volume)) {
    status.volume = volume->valueint;
  }

  cJSON *power =
    cJSON_GetObjectItemCaseSensitive(result, "power");

  status.powered = cJSON_IsNumber(power) &&
    power->valueint == 1;

  cJSON *name =
    cJSON_GetObjectItemCaseSensitive(result, "player_name");

  if (cJSON_IsString(name)) {
    strlcpy(status.player_name, name->valuestring,
        sizeof(status.player_name));
  }

  cJSON *connected =
    cJSON_GetObjectItemCaseSensitive(result, "player_connected");

  status.connected = cJSON_IsNumber(connected) &&
    connected->valueint == 1;

  cJSON *remote =
    cJSON_GetObjectItemCaseSensitive(result, "remoteMeta");

  cJSON *url =
    cJSON_GetObjectItemCaseSensitive(remote, "url");

  if (!cJSON_IsString(url)) {
    cJSON *playlist =
      cJSON_GetObjectItemCaseSensitive(result, "playlist_loop");

    cJSON *track = cJSON_GetArrayItem(playlist, 0);

    url = cJSON_GetObjectItemCaseSensitive(track, "url");
  }

  if (cJSON_IsString(url) &&
      strlen(url->valuestring) < sizeof(status.url)) {
    strlcpy(status.url, url->valuestring, sizeof(status.url));
  }

  cJSON_Delete(root);

  if (!query_muting(&status.muted)) {
    ESP_LOGW(TAG, "Unable to retrieve mute state");
    return;
  }

  xSemaphoreTake(status_mutex, portMAX_DELAY);

  current_status = status;
  status_updated_at_us = esp_timer_get_time();
  status_connection_generation = generation;
  status_valid = wifi_is_connected() &&
  generation == wifi_connection_generation();

  xSemaphoreGive(status_mutex);
}

static void lms_task(void *arg)
{
  uint32_t requests_seen = 0;
  lms_command_t command;

  wifi_wait_connected();

  if (!lms_player_ready()) {
    ESP_LOGI(TAG, "Discovering LMS players");
  }

  while (true) {
    wifi_wait_connected();

    uint32_t requests = atomic_load(&catalog_requests);

    if (requests != requests_seen || !lms_player_ready()) {
      requests_seen = requests;
      update_catalog();
    }

    if (lms_player_ready()) {
      poll_status();
    }

    if (xQueueReceive(
          command_queue,
          &command,
          pdMS_TO_TICKS(LMS_STATUS_POLL_MS)) == pdTRUE) {

      if (command.type == LMS_COMMAND_WAKE) {
        continue;
      }

      if (!wifi_is_connected() ||
        command.connection_generation != wifi_connection_generation()) {
        ESP_LOGW(TAG, "Discarding outdated playback command");
        continue;
      }

      switch (command.type) {
        case LMS_COMMAND_PLAY_URL:
          execute_play_url(command.url);
          break;

        case LMS_COMMAND_PLAY:
          execute_simple_command("play");
          break;

        case LMS_COMMAND_STOP:
          execute_simple_command("stop");
          break;
        case LMS_COMMAND_SET_VOLUME:
          execute_set_volume(command.volume);
          break;
        case LMS_COMMAND_SET_MUTING:
          execute_set_muting(command.muted);
          break;
        case LMS_COMMAND_WAKE:
          break;
      }
    }
  }
}

/*
 * A configured player is used as is, without discovery: if it is absent,
 * requests for it fail rather than control some other player.
 */
static bool load_settings(void)
{
  static settings_t settings;

  esp_err_t err = settings_get(&settings);
  bool loaded = err == ESP_OK && endpoint_build(
      jsonrpc_url, sizeof(jsonrpc_url),
      settings.lms_url, JSONRPC_PATH);

  if (loaded && settings.lms_player_id[0] != '\0') {
    strlcpy(player_id, settings.lms_player_id, sizeof(player_id));
    ESP_LOGI(TAG, "Using configured player: %s", player_id);
    atomic_store(&player_ready, true);
  }

  /* The copy holds the Wi-Fi password too */
  memset(&settings, 0, sizeof(settings));

  return loaded;
}

bool lms_init(void)
{
  if (!load_settings()) {
    ESP_LOGE(TAG, "Unable to read the LMS settings");
    return false;
  }

  status_mutex = xSemaphoreCreateMutex();

  if (status_mutex == NULL) {
    ESP_LOGE(TAG, "Unable to create status mutex");
    return false;
  }

  catalog_mutex = xSemaphoreCreateMutex();
  catalog = heap_caps_calloc(1, sizeof(*catalog), MALLOC_CAP_SPIRAM);
  fetched = heap_caps_calloc(1, sizeof(*fetched), MALLOC_CAP_SPIRAM);

  if (catalog_mutex == NULL || catalog == NULL || fetched == NULL) {
    ESP_LOGE(TAG, "Unable to create the player catalog");
    return false;
  }

  command_queue = xQueueCreate(
      LMS_COMMAND_QUEUE_SIZE,
      sizeof(lms_command_t)
      );

  if (command_queue == NULL) {
    ESP_LOGE(TAG, "Unable to create LMS command queue");

    vSemaphoreDelete(status_mutex);
    status_mutex = NULL;
    return false;
  }

  if (xTaskCreate(
        lms_task,
        "lms",
        8192,
        NULL,
        5,
        NULL) != pdPASS) {

    ESP_LOGE(TAG, "Unable to create LMS task");

    vQueueDelete(command_queue);
    command_queue = NULL;

    vSemaphoreDelete(status_mutex);
    status_mutex = NULL;
    return false;
  }

  return true;
}

void lms_catalog_refresh(void)
{
  atomic_fetch_add(&catalog_requests, 1);

  if (command_queue != NULL) {
    /* If the queue is full, the task is about to wake anyway */
    lms_command_t command = { .type = LMS_COMMAND_WAKE };

    xQueueSend(command_queue, &command, 0);
  }
}

bool lms_catalog_get(lms_catalog_t *out)
{
  /* command_queue is only set once the task is able to run */
  if (out == NULL || command_queue == NULL ||
      xSemaphoreTake(catalog_mutex, 0) != pdTRUE) {
    return false;
  }

  *out = *catalog;

  bool pending = catalog_answered != atomic_load(&catalog_requests);
  bool outdated =
    catalog_connection_generation != wifi_connection_generation();

  xSemaphoreGive(catalog_mutex);

  if (!wifi_is_connected() || (!pending && outdated)) {
    out->state = LMS_CATALOG_UNAVAILABLE;
    out->count = 0;
    out->truncated = false;
  } else if (pending) {
    out->state = LMS_CATALOG_LOADING;
  }

  return true;
}

bool lms_player_ready(void)
{
  return atomic_load(&player_ready);
}

const char *lms_player_id(void)
{
  return lms_player_ready() ? player_id : NULL;
}

bool lms_play_url(const char *url)
{
  if (command_queue == NULL ||
      !lms_player_ready() ||
      url == NULL ||
      url[0] == '\0' ||
      strlen(url) >= LMS_URL_CAPACITY) {
    return false;
  }

  lms_command_t command = {
    .type = LMS_COMMAND_PLAY_URL,
  };

  strlcpy(command.url, url, sizeof(command.url));

  command.connection_generation = wifi_connection_generation();

  if (!wifi_is_connected()) {
    return false;
  }

  return xQueueSend(command_queue, &command, 0) == pdTRUE;
}

bool lms_get_status(lms_status_t *status)
{
  if (status == NULL || status_mutex == NULL) {
    return false;
  }

  if (xSemaphoreTake(status_mutex, 0) != pdTRUE) {
    return false;
  }

  bool valid = status_valid &&
  wifi_is_connected() &&
  status_connection_generation == wifi_connection_generation() &&
  (esp_timer_get_time() - status_updated_at_us) < LMS_STATUS_MAX_AGE_US;

  if (valid) {
    *status = current_status;
  }

  xSemaphoreGive(status_mutex);

  return valid;
}

bool lms_play(void)
{
  if (command_queue == NULL || !lms_player_ready()) {
    return false;
  }

  lms_command_t command = {
    .type = LMS_COMMAND_PLAY,
  };

  command.connection_generation = wifi_connection_generation();

  if (!wifi_is_connected()) {
    return false;
  }

  return xQueueSend(command_queue, &command, 0) == pdTRUE;
}

bool lms_stop(void)
{
  if (command_queue == NULL || !lms_player_ready()) {
    return false;
  }

  lms_command_t command = {
    .type = LMS_COMMAND_STOP,
  };

  command.connection_generation = wifi_connection_generation();

  if (!wifi_is_connected()) {
    return false;
  }

  return xQueueSend(command_queue, &command, 0) == pdTRUE;
}

bool lms_set_volume(int volume)
{
    if (command_queue == NULL ||
        !lms_player_ready() ||
        volume < 0 ||
        volume > 100) {
        return false;
    }

    lms_command_t command = {
        .type = LMS_COMMAND_SET_VOLUME,
        .volume = volume,
    };

    command.connection_generation = wifi_connection_generation();

    if (!wifi_is_connected()) {
      return false;
    }

    return xQueueSend(command_queue, &command, 0) == pdTRUE;
}

bool lms_set_muting(bool muted)
{
    if (command_queue == NULL || !lms_player_ready()) {
        return false;
    }

    lms_command_t command = {
        .type = LMS_COMMAND_SET_MUTING,
        .muted = muted,
    };
    command.connection_generation = wifi_connection_generation();

    if (!wifi_is_connected()) {
      return false;
    }

    return xQueueSend(command_queue, &command, 0) == pdTRUE;
}

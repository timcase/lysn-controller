#include "artwork.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp32s3/rom/tjpgd.h"
#include "wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#define ARTWORK_MAX_JPEG_SIZE (256 * 1024)
#define ARTWORK_JPEG_WORK_SIZE (8 * 1024)

static const char *TAG = "lysn_artwork";

#define ARTWORK_URL_CAPACITY 512

typedef struct {
  char url[ARTWORK_URL_CAPACITY];
} artwork_request_t;

static QueueHandle_t artwork_queue;

#define ARTWORK_PREFETCH_CAPACITY 8

static QueueHandle_t artwork_prefetch_queue;
static SemaphoreHandle_t artwork_mutex;

#define ARTWORK_CACHE_CAPACITY 8

typedef struct {
  char url[ARTWORK_URL_CAPACITY];
  lv_img_dsc_t image;
  uint64_t last_used;
} artwork_cache_entry_t;

static artwork_cache_entry_t cache[ARTWORK_CACHE_CAPACITY];
static uint64_t cache_clock = 0;

static uint16_t *display_pixels;
#define ARTWORK_MAX_PIXELS (320 * 320)

typedef struct {
  uint8_t *data;
  size_t length;
  size_t capacity;
  bool overflow;
} artwork_response_t;

typedef struct {
  const uint8_t *jpeg_data;
  size_t jpeg_length;
  size_t jpeg_offset;

  uint16_t *pixels;
  uint16_t width;
  uint16_t height;
} artwork_decode_t;

static void artwork_task(void *arg);

static UINT jpeg_input_cb(JDEC *decoder, BYTE *buffer, UINT count)
{
  artwork_decode_t *ctx = decoder->device;

  size_t remaining = ctx->jpeg_length - ctx->jpeg_offset;

  if (count > remaining) {
    count = remaining;
  }

  if (buffer != NULL) {
    memcpy(buffer, ctx->jpeg_data + ctx->jpeg_offset, count);
  }

  ctx->jpeg_offset += count;

  return count;
}

static UINT jpeg_output_cb(JDEC *decoder, void *bitmap, JRECT *rect)
{
  artwork_decode_t *ctx = decoder->device;
  const uint8_t *src = bitmap;

  if (rect->right >= ctx->width ||
      rect->bottom >= ctx->height) {
    return 0;
  }

  for (unsigned int y = rect->top; y <= rect->bottom; y++) {
    for (unsigned int x = rect->left; x <= rect->right; x++) {
      uint8_t r = *src++;
      uint8_t g = *src++;
      uint8_t b = *src++;

      uint16_t pixel =
        ((r & 0xF8) << 8) |
        ((g & 0xFC) << 3) |
        (b >> 3);

      ctx->pixels[y * ctx->width + x] = pixel;
    }
  }

  return 1;
}

static bool decode_jpeg(artwork_decode_t *ctx)
{
  JDEC decoder = {0};

  void *work = malloc(ARTWORK_JPEG_WORK_SIZE);
  if (work == NULL) {
    return false;
  }

  ctx->jpeg_offset = 0;
  ctx->pixels = NULL;

  JRESULT result = jd_prepare(
      &decoder,
      jpeg_input_cb,
      work,
      ARTWORK_JPEG_WORK_SIZE,
      ctx
      );

  if (result != JDR_OK) {
    ESP_LOGW(TAG, "JPEG preparation failed: %d", result);
    free(work);
    return false;
  }

  uint8_t scale = 0;

  while (scale < 3 &&
      ((decoder.width >> scale) > 320 ||
       (decoder.height >> scale) > 320)) {
    scale++;
  }

  unsigned int width = decoder.width >> scale;
  unsigned int height = decoder.height >> scale;

  if (width == 0 || height == 0 ||
      width > 320 || height > 320) {
    free(work);
    return false;
  }

  ctx->width = width;
  ctx->height = height;

  ctx->pixels = heap_caps_malloc(
      width * height * sizeof(uint16_t),
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
      );

  if (ctx->pixels == NULL) {
    free(work);
    return false;
  }

  result = jd_decomp(&decoder, jpeg_output_cb, scale);

  free(work);

  if (result != JDR_OK) {
    ESP_LOGW(TAG, "JPEG decoding failed: %d", result);
    free(ctx->pixels);
    ctx->pixels = NULL;
    return false;
  }

  ESP_LOGI(TAG, "Decoded artwork: %u x %u", width, height);

  return true;
}

static esp_err_t http_event_handler(esp_http_client_event_t *event)
{
  artwork_response_t *response = event->user_data;

  /* Redirect bodies also arrive as data, so start each response clean. */
  if (event->event_id == HTTP_EVENT_HEADERS_SENT) {
    response->length = 0;
    response->overflow = false;
  } else if (event->event_id == HTTP_EVENT_ON_DATA) {
    if (response->length == 0) {
      ESP_LOGI(TAG, "First artwork data received");
    }
    if (response->overflow ||
        event->data_len > response->capacity - response->length) {
      response->overflow = true;
      return ESP_FAIL;
    }

    memcpy(response->data + response->length,
        event->data,
        event->data_len);

    response->length += event->data_len;
  }

  return ESP_OK;
}

static bool download_jpeg(const char *url, artwork_response_t *response)
{
  static esp_http_client_handle_t client = NULL;

  response->length = 0;
  response->overflow = false;

  if (client == NULL) {
    esp_http_client_config_t config = {
      .url = url,
      .event_handler = http_event_handler,
      .user_data = response,
      .crt_bundle_attach = esp_crt_bundle_attach,
      .timeout_ms = 15000,
    };

    client = esp_http_client_init(&config);

    if (client == NULL) {
      return false;
    }
  } else {
    esp_err_t err = esp_http_client_set_url(client, url);

    if (err != ESP_OK) {
      esp_http_client_cleanup(client);
      client = NULL;
      return false;
    }
  }

  ESP_LOGI(TAG, "Starting artwork download");

  esp_err_t err = esp_http_client_perform(client);
  int status = esp_http_client_get_status_code(client);

  if (err != ESP_OK || status != 200 ||
      response->overflow || response->length == 0) {

    ESP_LOGW(TAG, "Artwork download failed: HTTP %d, %s",
        status, esp_err_to_name(err));

    esp_http_client_cleanup(client);
    client = NULL;

    return false;
  }

  ESP_LOGI(TAG, "Downloaded %zu bytes of artwork", response->length);

  return true;
}

bool artwork_init(void)
{
  artwork_mutex = xSemaphoreCreateMutex();

  artwork_queue = xQueueCreate(
      1, sizeof(artwork_request_t));

  artwork_prefetch_queue = xQueueCreate(
    ARTWORK_PREFETCH_CAPACITY,
    sizeof(artwork_request_t));

  display_pixels = heap_caps_malloc(
      ARTWORK_MAX_PIXELS * sizeof(uint16_t),
      MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT
      );

  if (artwork_mutex == NULL ||
      artwork_queue == NULL ||
      artwork_prefetch_queue == NULL ||
      display_pixels == NULL) {
    goto fail;
  }

  if (xTaskCreate(artwork_task, "artwork",
        8192, NULL, 4, NULL) != pdPASS) {
    goto fail;
  }

  ESP_LOGI(TAG, "Artwork worker initialized");
  return true;

fail:
  ESP_LOGE(TAG, "Artwork initialization failed");

  if (artwork_mutex != NULL) {
    vSemaphoreDelete(artwork_mutex);
    artwork_mutex = NULL;
  }

  if (artwork_queue != NULL) {
    vQueueDelete(artwork_queue);
    artwork_queue = NULL;
  }

  if (artwork_prefetch_queue != NULL) {
    vQueueDelete(artwork_prefetch_queue);
    artwork_prefetch_queue = NULL;
  }

  free(display_pixels);
  display_pixels = NULL;

  return false;
}

static artwork_cache_entry_t *cache_find(const char *url)
{
  for (size_t i = 0; i < ARTWORK_CACHE_CAPACITY; i++) {
    if (cache[i].image.data != NULL &&
        strcmp(cache[i].url, url) == 0) {
      return &cache[i];
    }
  }

  return NULL;
}

static artwork_cache_entry_t *cache_select_slot(void)
{
  artwork_cache_entry_t *oldest = &cache[0];

  for (size_t i = 0; i < ARTWORK_CACHE_CAPACITY; i++) {
    if (cache[i].image.data == NULL) {
      return &cache[i];
    }

    if (cache[i].last_used < oldest->last_used) {
      oldest = &cache[i];
    }
  }

  return oldest;
}

bool artwork_get(const char *url, lv_img_dsc_t *image)
{
  if (url == NULL || image == NULL ||
      artwork_mutex == NULL || display_pixels == NULL) {
    return false;
  }

  if (xSemaphoreTake(artwork_mutex, 0) != pdTRUE) {
    return false;
  }

  artwork_cache_entry_t *entry = cache_find(url);
  bool found = entry != NULL;

  if (found) {
    entry->last_used = ++cache_clock;

    memcpy(display_pixels,
        entry->image.data,
        entry->image.data_size);

    *image = entry->image;
    image->data = (const uint8_t *)display_pixels;
  }

  xSemaphoreGive(artwork_mutex);

  return found;
}

bool artwork_request(const char *url)
{
  if (artwork_queue == NULL ||
      url == NULL ||
      url[0] == '\0' ||
      strlen(url) >= ARTWORK_URL_CAPACITY) {
    return false;
  }

  artwork_request_t request = {0};

  strlcpy(request.url, url, sizeof(request.url));

  return xQueueOverwrite(artwork_queue, &request) == pdPASS;
}

bool artwork_prefetch(const char *url)
{
  if (artwork_prefetch_queue == NULL ||
      url == NULL ||
      url[0] == '\0' ||
      strlen(url) >= ARTWORK_URL_CAPACITY) {
    return false;
  }

  if (xSemaphoreTake(artwork_mutex, 0) != pdTRUE) {
    return false;
  }

  bool already_cached = cache_find(url) != NULL;

  xSemaphoreGive(artwork_mutex);

  if (already_cached) {
    return true;
  }

  artwork_request_t request = {0};

  strlcpy(request.url, url, sizeof(request.url));

  return xQueueSend(artwork_prefetch_queue, &request, 0) == pdPASS;
}

static void artwork_task(void *arg)
{
  artwork_response_t response = {
    .capacity = ARTWORK_MAX_JPEG_SIZE,
    .data = heap_caps_malloc(
        ARTWORK_MAX_JPEG_SIZE,
        MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)
  };

  if (response.data == NULL) {
    ESP_LOGE(TAG, "Unable to allocate JPEG buffer");
    vTaskDelete(NULL);
    return;
  }

  artwork_request_t request;

  while (true) {
    if (xQueueReceive(artwork_queue, &request, 0) != pdTRUE) {
      if (xQueueReceive(artwork_prefetch_queue, &request, 0) != pdTRUE) {
        vTaskDelay(pdMS_TO_TICKS(50));
        continue;
      }
    }

    xSemaphoreTake(artwork_mutex, portMAX_DELAY);

    artwork_cache_entry_t *existing = cache_find(request.url);
    bool already_cached = existing != NULL;

    if (already_cached) {
      existing->last_used = ++cache_clock;
    }

    xSemaphoreGive(artwork_mutex);

    if (already_cached) {
      continue;
    }

    wifi_wait_connected();

    if (!download_jpeg(request.url, &response)) {
      ESP_LOGI(TAG, "Retrying artwork download");

      if (!download_jpeg(request.url, &response)) {
        continue;
      }
    }

    artwork_decode_t ctx = {
      .jpeg_data = response.data,
      .jpeg_length = response.length
    };

    if (!decode_jpeg(&ctx)) {
      continue;
    }

    xSemaphoreTake(artwork_mutex, portMAX_DELAY);

    artwork_cache_entry_t *entry = cache_select_slot();

    if (entry->image.data != NULL) {
      ESP_LOGI(TAG, "Evicting cached artwork: %s", entry->url);
      free((void *)entry->image.data);
    }

    entry->image = (lv_img_dsc_t) {
      .header.cf = LV_IMG_CF_TRUE_COLOR,
      .header.w = ctx.width,
      .header.h = ctx.height,
      .data_size = ctx.width * ctx.height * sizeof(uint16_t),
      .data = (const uint8_t *)ctx.pixels
    };

    strlcpy(entry->url, request.url, sizeof(entry->url));
    entry->last_used = ++cache_clock;

    ESP_LOGI(TAG, "Artwork added to cache");

    xSemaphoreGive(artwork_mutex);
  }
}

#include "wifi.h"
#include "settings.h"

#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/semphr.h"
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "lysn_wifi";
static _Atomic uint32_t connection_generation = 0;

#define WIFI_CONNECTED_BIT BIT0
/* A full scan takes a few seconds */
#define SCAN_TIMEOUT_US (10 * 1000000)

/* Scan requests are handled by the event task, like Wi-Fi events */
ESP_EVENT_DEFINE_BASE(LYSN_WIFI_EVENT);

enum { SCAN_REQUESTED, SCAN_TIMED_OUT };

static EventGroupHandle_t wifi_event_group;
static esp_netif_t *sta_netif;

/* Used by the event task only */
static enum {
  SCAN_NONE,
  SCAN_WAITING,   /* for a connection attempt to stop */
  SCAN_ACTIVE,
} scan_phase;
static esp_timer_handle_t scan_timer;
static network_scan_t *found;     /* being collected, in PSRAM */

/* Published results, in PSRAM, guarded by the mutex */
static SemaphoreHandle_t scan_mutex;
static network_scan_t *results;

static network_security_t security_of(wifi_auth_mode_t mode,
    const char **name)
{
  switch (mode) {
    case WIFI_AUTH_OPEN:
      *name = "Open";
      return NETWORK_OPEN;
    case WIFI_AUTH_WPA2_PSK:
      *name = "WPA2";
      return NETWORK_PERSONAL;
    case WIFI_AUTH_WPA_WPA2_PSK:
      *name = "WPA/WPA2";
      return NETWORK_PERSONAL;
    case WIFI_AUTH_WPA3_PSK:
    case WIFI_AUTH_WPA3_EXT_PSK:
      *name = "WPA3";
      return NETWORK_PERSONAL;
    case WIFI_AUTH_WPA2_WPA3_PSK:
    case WIFI_AUTH_WPA3_EXT_PSK_MIXED_MODE:
      *name = "WPA2/WPA3";
      return NETWORK_PERSONAL;
    /* The driver won't join these with a password by default */
    case WIFI_AUTH_WEP:
      *name = "WEP, not supported";
      return NETWORK_UNSUPPORTED;
    case WIFI_AUTH_WPA_PSK:
      *name = "WPA, not supported";
      return NETWORK_UNSUPPORTED;
    case WIFI_AUTH_ENTERPRISE:
    case WIFI_AUTH_WPA_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA2_WPA3_ENTERPRISE:
    case WIFI_AUTH_WPA3_ENT_192:
      *name = "Enterprise, not supported";
      return NETWORK_UNSUPPORTED;
    default:
      *name = "Security not supported";
      return NETWORK_UNSUPPORTED;
  }
}

/* Merge an access point, keeping the strongest networks */
static void add_network(network_scan_t *scan, const char *ssid,
    int8_t rssi, wifi_auth_mode_t mode)
{
  const char *auth;
  network_security_t security = security_of(mode, &auth);
  network_t *slot = NULL;

  /* Hidden networks have no name to show */
  if (ssid[0] == '\0') {
    return;
  }

  for (size_t i = 0; i < scan->count; i++) {
    network_t *network = &scan->networks[i];

    if (network->security == security &&
        strcmp(network->ssid, ssid) == 0) {
      if (rssi > network->rssi) {
        network->rssi = rssi;
        network->auth = auth;
      }
      return;
    }

    if (!network->connected &&
        (slot == NULL || network->rssi < slot->rssi)) {
      slot = network;
    }
  }

  /* slot is the weakest; the connected network is never dropped */
  if (scan->count < WIFI_MAX_NETWORKS) {
    slot = &scan->networks[scan->count++];
  } else {
    scan->truncated = true;

    if (rssi <= slot->rssi) {
      return;
    }
  }

  memset(slot, 0, sizeof(*slot));
  strlcpy(slot->ssid, ssid, sizeof(slot->ssid));
  slot->rssi = rssi;
  slot->security = security;
  slot->auth = auth;
}

/* The connected network first, then by signal strength */
static int compare_networks(const void *a, const void *b)
{
  const network_t *x = a;
  const network_t *y = b;

  if (x->connected != y->connected) {
    return y->connected - x->connected;
  }

  return y->rssi - x->rssi;
}

/* Move the driver's records into found */
static void collect_networks(void)
{
  wifi_ap_record_t record;
  char ssid[33];

  memset(found, 0, sizeof(*found));

  /* The network in use goes in first: the scan can even miss it */
  if (wifi_is_connected() &&
      esp_wifi_sta_get_ap_info(&record) == ESP_OK) {
    strlcpy(ssid, (const char *)record.ssid, sizeof(ssid));
    add_network(found, ssid, record.rssi, record.authmode);

    if (found->count == 1) {
      found->networks[0].connected = true;
    }
  }

  while (esp_wifi_scan_get_ap_record(&record) == ESP_OK) {
    strlcpy(ssid, (const char *)record.ssid, sizeof(ssid));
    add_network(found, ssid, record.rssi, record.authmode);
  }

  esp_wifi_clear_ap_list();

  qsort(found->networks, found->count, sizeof(found->networks[0]),
      compare_networks);
}

/* Publish the outcome and resume connecting */
static void finish_scan(network_scan_state_t state)
{
  esp_timer_stop(scan_timer);
  scan_phase = SCAN_NONE;

  xSemaphoreTake(scan_mutex, portMAX_DELAY);

  if (state == NETWORK_SCAN_READY) {
    results->count = found->count;
    results->truncated = found->truncated;
    memcpy(results->networks, found->networks,
        sizeof(results->networks));
  }

  results->state = state;
  results->revision++;
  xSemaphoreGive(scan_mutex);

  if (!wifi_is_connected()) {
    esp_wifi_connect();
  }
}

static void start_scan(void)
{
  esp_err_t err = esp_wifi_scan_start(NULL, false);

  if (err == ESP_OK) {
    scan_phase = SCAN_ACTIVE;
  } else if (err == ESP_ERR_WIFI_STATE && scan_phase == SCAN_NONE &&
      !wifi_is_connected()) {
    /* Connecting: scan once the attempt has stopped */
    scan_phase = SCAN_WAITING;
    esp_wifi_disconnect();
  } else {
    ESP_LOGW(TAG, "Scan failed: %s", esp_err_to_name(err));
    finish_scan(NETWORK_SCAN_FAILED);
  }
}

static void scan_event_handler(
    void *arg,
    esp_event_base_t event_base,
    int32_t event_id,
    void *event_data)
{
  if (event_id == SCAN_REQUESTED && scan_phase == SCAN_NONE) {
    esp_timer_start_once(scan_timer, SCAN_TIMEOUT_US);
    start_scan();
  } else if (event_id == SCAN_TIMED_OUT && scan_phase != SCAN_NONE) {
    ESP_LOGW(TAG, "Scan timed out");
    esp_wifi_scan_stop();
    esp_wifi_clear_ap_list();
    finish_scan(NETWORK_SCAN_FAILED);
  }
}

static void scan_timer_cb(void *arg)
{
  esp_event_post(LYSN_WIFI_EVENT, SCAN_TIMED_OUT, NULL, 0,
      pdMS_TO_TICKS(100));
}

void wifi_scan_request(void)
{
  xSemaphoreTake(scan_mutex, portMAX_DELAY);

  bool running = results->state == NETWORK_SCAN_RUNNING;

  results->state = NETWORK_SCAN_RUNNING;
  xSemaphoreGive(scan_mutex);

  if (running || esp_event_post(LYSN_WIFI_EVENT, SCAN_REQUESTED,
        NULL, 0, pdMS_TO_TICKS(50)) == ESP_OK) {
    return;
  }

  xSemaphoreTake(scan_mutex, portMAX_DELAY);
  results->state = NETWORK_SCAN_FAILED;
  results->revision++;
  xSemaphoreGive(scan_mutex);
}

bool wifi_scan_get(network_scan_t *out)
{
  if (xSemaphoreTake(scan_mutex, pdMS_TO_TICKS(20)) != pdTRUE) {
    return false;
  }

  *out = *results;
  xSemaphoreGive(scan_mutex);
  return true;
}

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

        if (scan_phase == SCAN_WAITING) {
            start_scan();
        } else if (scan_phase == SCAN_NONE) {
            ESP_LOGW(TAG, "Disconnected, reconnecting");
            esp_wifi_connect();
        }

    } else if (event_base == WIFI_EVENT &&
               event_id == WIFI_EVENT_SCAN_DONE) {

        wifi_event_sta_scan_done_t *done = event_data;

        if (scan_phase != SCAN_ACTIVE) {
            esp_wifi_clear_ap_list();
        } else if (done->status == 0) {
            collect_networks();
            finish_scan(NETWORK_SCAN_READY);
        } else {
            esp_wifi_clear_ap_list();
            finish_scan(NETWORK_SCAN_FAILED);
        }

    } else if (event_base == IP_EVENT &&
               event_id == IP_EVENT_STA_GOT_IP) {

        ip_event_got_ip_t *event = event_data;

        ESP_LOGI(TAG, "Connected: " IPSTR,
                 IP2STR(&event->ip_info.ip));
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static void scan_init(void)
{
  scan_mutex = xSemaphoreCreateMutex();
  results = heap_caps_calloc(1, sizeof(*results), MALLOC_CAP_SPIRAM);
  found = heap_caps_calloc(1, sizeof(*found), MALLOC_CAP_SPIRAM);
  configASSERT(scan_mutex != NULL && results != NULL && found != NULL);
  results->state = NETWORK_SCAN_READY;

  const esp_timer_create_args_t timer = {
    .callback = scan_timer_cb,
    .name = "wifi_scan",
  };

  ESP_ERROR_CHECK(esp_timer_create(&timer, &scan_timer));
  ESP_ERROR_CHECK(esp_event_handler_register(
      LYSN_WIFI_EVENT, ESP_EVENT_ANY_ID, scan_event_handler, NULL));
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

    sta_netif = esp_netif_create_default_wifi_sta();
    configASSERT(sta_netif != NULL);

    /* The driver logs the SSID at info level */
    esp_log_level_set("wifi", ESP_LOG_WARN);

    wifi_init_config_t init_config = WIFI_INIT_CONFIG_DEFAULT();

    ESP_ERROR_CHECK(esp_wifi_init(&init_config));

    /*
     * The settings module stores the credentials, so stop the driver
     * keeping its own copy in flash, and clear one saved earlier.
     */
    ESP_ERROR_CHECK(esp_wifi_restore());
    ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));

    scan_init();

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
    wifi_config.sta.sae_pwe_h2e = WPA3_SAE_PWE_BOTH;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &wifi_config));
    memset(&wifi_config, 0, sizeof(wifi_config));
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

void wifi_get_info(wifi_info_t *info)
{
  memset(info, 0, sizeof(*info));
  info->connected = wifi_is_connected();

  uint8_t mac[6];

  if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
    snprintf(info->mac, sizeof(info->mac),
        "%02X:%02X:%02X:%02X:%02X:%02X",
        mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  }

  if (!info->connected) {
    return;
  }

  esp_netif_ip_info_t ip;

  if (esp_netif_get_ip_info(sta_netif, &ip) == ESP_OK) {
    snprintf(info->ip, sizeof(info->ip), IPSTR, IP2STR(&ip.ip));
  }

  info->has_rssi = esp_wifi_sta_get_rssi(&info->rssi) == ESP_OK;
}

uint32_t wifi_connection_generation(void)
{
  return atomic_load(&connection_generation);
}

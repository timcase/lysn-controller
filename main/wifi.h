#ifndef LYSN_WIFI_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define LYSN_WIFI_H

typedef struct {
  bool connected;
  char ip[16];      /* "" unless connected */
  bool has_rssi;
  int rssi;         /* dBm */
  char mac[18];     /* "" if unreadable */
} wifi_info_t;

#define WIFI_MAX_NETWORKS 32

typedef enum {
  NETWORK_OPEN,
  NETWORK_PERSONAL,     /* password protected, WPA2 or WPA3 */
  NETWORK_UNSUPPORTED,
} network_security_t;

/* One SSID and security type, however many access points offer it */
typedef struct {
  char ssid[33];
  int8_t rssi;          /* dBm, of the strongest access point */
  network_security_t security;
  const char *auth;     /* a static name such as "WPA2" */
  bool connected;       /* joined when the scan ended */
} network_t;

typedef enum {
  NETWORK_SCAN_RUNNING,
  NETWORK_SCAN_READY,
  NETWORK_SCAN_FAILED,
} network_scan_state_t;

typedef struct {
  network_scan_state_t state;
  uint32_t revision;    /* changes when a scan ends */
  bool truncated;       /* weaker networks were left out */
  size_t count;         /* the last successful scan's, strongest first */
  network_t networks[WIFI_MAX_NETWORKS];
} network_scan_t;

/*
 * Scan in the background, unless a scan is already running. While
 * disconnected, reconnecting pauses until the scan ends. Safe to call
 * from any task.
 */
void wifi_scan_request(void);

/* False if the results are unavailable */
bool wifi_scan_get(network_scan_t *out);

/* Reads local driver state only; no network traffic */
void wifi_get_info(wifi_info_t *info);

bool wifi_is_connected(void);
uint32_t wifi_connection_generation(void);
void wifi_init(void);
void wifi_wait_connected(void);

#endif

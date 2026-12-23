#ifndef LYSN_WIFI_H
#include <stdbool.h>
#include <stdint.h>

#define LYSN_WIFI_H

typedef struct {
  bool connected;
  char ip[16];      /* "" unless connected */
  bool has_rssi;
  int rssi;         /* dBm */
  char mac[18];     /* "" if unreadable */
} wifi_info_t;

/* Reads local driver state only; no network traffic */
void wifi_get_info(wifi_info_t *info);

bool wifi_is_connected(void);
uint32_t wifi_connection_generation(void);
void wifi_init(void);
void wifi_wait_connected(void);

#endif

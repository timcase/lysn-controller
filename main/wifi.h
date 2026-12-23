#ifndef LYSN_WIFI_H
#include <stdbool.h>
#include <stdint.h>

#define LYSN_WIFI_H

bool wifi_is_connected(void);
uint32_t wifi_connection_generation(void);
void wifi_init(void);
void wifi_wait_connected(void);

#endif

#ifndef LYSN_AZURACAST_H
#define LYSN_AZURACAST_H

#include <stddef.h>
#include <stdbool.h>

#define AZURACAST_MAX_STATIONS 32

typedef struct {
    int id;
    char name[64];
    char shortcode[64];
    char listen_url[256];
} azuracast_station_t;

void azuracast_init(void);

size_t azuracast_station_count(void);
const azuracast_station_t *azuracast_station_at(size_t index);
bool azuracast_catalog_ready(void);

#endif

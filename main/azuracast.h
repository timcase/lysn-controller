#ifndef LYSN_AZURACAST_H
#define LYSN_AZURACAST_H

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define AZURACAST_MAX_STATIONS 32
#define AZURACAST_METADATA_MAX_AGE_US (30LL * 1000000)

typedef struct {
    int id;
    char name[64];
    char shortcode[64];
    char listen_url[256];
} azuracast_station_t;

typedef enum {
    AZURACAST_SERVER_CHECKING,  /* no result on this connection yet */
    AZURACAST_SERVER_AVAILABLE,
    AZURACAST_SERVER_UNAVAILABLE,
} azuracast_server_t;

/* False if the service could not be started */
bool azuracast_init(void);

/* The result of the latest request. Never blocks. */
azuracast_server_t azuracast_server_status(void);

size_t azuracast_station_count(void);
const azuracast_station_t *azuracast_station_at(size_t index);
typedef struct {
    int station_id;
    char artist[256];
    char title[256];
    char album[256];
    char art_url[512];
    int duration;
    int elapsed;
    int remaining;
    int64_t fetched_at_us;
} azuracast_now_playing_t;

bool azuracast_catalog_ready(void);

bool azuracast_get_now_playing(
    int station_id,
    azuracast_now_playing_t *now_playing
);


#endif

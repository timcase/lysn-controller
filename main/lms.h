#ifndef LYSN_LMS_H
#define LYSN_LMS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "settings.h"

#define LMS_MAX_PLAYERS 32

typedef enum {
    LMS_MODE_UNKNOWN,
    LMS_MODE_STOPPED,
    LMS_MODE_PLAYING,
    LMS_MODE_PAUSED,
} lms_playback_mode_t;

typedef struct {
    lms_playback_mode_t mode;
    int volume;
    bool muted;
    bool powered;
    bool connected;
    char url[256];
    char player_name[64];  /* "" if LMS didn't report one */
} lms_status_t;

typedef struct {
    char id[SETTINGS_LMS_PLAYER_ID_SIZE];  /* never "" */
    char name[64];                         /* UTF-8, may be "" */
    bool connected;
} lms_player_t;

typedef enum {
    LMS_CATALOG_LOADING,      /* a refresh is pending */
    LMS_CATALOG_READY,        /* count may be 0 */
    LMS_CATALOG_UNAVAILABLE,  /* no Wi-Fi, or the request failed */
} lms_catalog_state_t;

/* The players LMS reported, in its order */
typedef struct {
    lms_catalog_state_t state;
    uint32_t revision;        /* changes when the list below does */
    bool truncated;           /* LMS has more than LMS_MAX_PLAYERS */
    size_t count;             /* 0 when unavailable */
    lms_player_t players[LMS_MAX_PLAYERS];
} lms_catalog_t;

/* False if the service could not be started */
bool lms_init(void);

/*
 * Ask the LMS task to fetch the player list again. Never blocks, and
 * never changes which player is controlled.
 */
void lms_catalog_refresh(void);

/*
 * Copy the latest catalog; safe from any task. Never blocks: returns
 * false if the catalog is being updated or doesn't exist.
 */
bool lms_catalog_get(lms_catalog_t *out);

bool lms_player_ready(void);
const char *lms_player_id(void);

bool lms_get_status(lms_status_t *status);

bool lms_play_url(const char *url);
bool lms_play(void);
bool lms_stop(void);

bool lms_set_volume(int volume);
bool lms_set_muting(bool muted);

#endif

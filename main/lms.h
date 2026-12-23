#ifndef LYSN_LMS_H
#define LYSN_LMS_H

#include <stdbool.h>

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

void lms_init(void);

bool lms_player_ready(void);
const char *lms_player_id(void);

bool lms_get_status(lms_status_t *status);

bool lms_play_url(const char *url);
bool lms_play(void);
bool lms_stop(void);

bool lms_set_volume(int volume);
bool lms_set_muting(bool muted);

#endif

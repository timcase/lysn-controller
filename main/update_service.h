#ifndef LYSN_UPDATE_SERVICE_H
#define LYSN_UPDATE_SERVICE_H

#include <stdbool.h>
#include "firmware_update.h"

/*
 * Runs manually requested checks and installs on a task of its own, one
 * at a time, and keeps a status that the UI polls. Every function is
 * safe from the LVGL task: none of them waits for the network or flash,
 * except update_service_dismiss_rollback(), which writes a few bytes.
 */

typedef enum {
    UPDATE_IDLE,            /* not checked since startup */
    UPDATE_CHECKING,
    UPDATE_UP_TO_DATE,
    UPDATE_AVAILABLE,
    UPDATE_CHECK_FAILED,
    UPDATE_DOWNLOADING,
    UPDATE_VERIFYING,
    UPDATE_RESTARTING,
    UPDATE_INSTALL_FAILED,
    UPDATE_RESTART_FAILED,  /* installed: power cycle to finish */
} update_state_t;

typedef struct {
    update_state_t state;
    firmware_result_t result;              /* why it failed */
    int percent;                           /* downloaded */
    char version[UPDATE_VERSION_SIZE];     /* offered by the server */
    char rolled_back[UPDATE_VERSION_SIZE]; /* failed here; "" if none */
    bool rollback_unseen;                  /* not yet acknowledged */
} update_status_t;

/* Call once, from app_main, after NVS is initialized */
bool update_service_init(void);

/* False if this firmware was built without an update server */
bool update_service_configured(void);

/* Start a check. False, changing nothing, if one can't start now */
bool update_service_check(void);

/* Install the release the last check found, only from UPDATE_AVAILABLE */
bool update_service_install(void);

/* True while a check or an install is running */
bool update_service_busy(void);

void update_service_get(update_status_t *out);

/* The user has seen the rollback notice */
void update_service_dismiss_rollback(void);

#if CONFIG_LYSN_OTA_TEST_HOOK
/* TEST ONLY: use another manifest */
void update_service_set_url(const char *url);
#endif

#endif

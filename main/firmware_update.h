#ifndef LYSN_FIRMWARE_UPDATE_H
#define LYSN_FIRMWARE_UPDATE_H

#include "update_manifest.h"

/*
 * Over-the-air updates into the inactive application slot. Nothing calls
 * these on its own: updates are never automatic.
 *
 * Both calls block on the network and use TLS, so call them from a task
 * with at least 8 KB of stack, never from the LVGL or event task.
 */

typedef enum {
    FIRMWARE_DOWNLOADING,
    FIRMWARE_VERIFYING,
} firmware_phase_t;

typedef struct {
    const char *manifest_url;  /* https only */
    const char *ca_pem;        /* NULL for the public CA bundle */
    /* Optional. Called on the installing task; percent is downloaded */
    void (*progress)(firmware_phase_t phase, int percent, void *context);
    void *context;
} firmware_source_t;

typedef enum {
    FIRMWARE_OK,
    FIRMWARE_UP_TO_DATE,
    FIRMWARE_BUSY,            /* another check or install is running */
    FIRMWARE_UNCONFIRMED,     /* the running image isn't accepted yet */
    FIRMWARE_NETWORK,         /* couldn't fetch the manifest */
    FIRMWARE_BAD_MANIFEST,
    FIRMWARE_INCOMPATIBLE,
    FIRMWARE_TOO_LARGE,       /* for the inactive slot */
    FIRMWARE_ROLLED_BACK,     /* this version already failed here */
    FIRMWARE_SETTINGS,        /* settings can't be preserved */
    FIRMWARE_DOWNLOAD,        /* interrupted or incomplete */
    FIRMWARE_INVALID_IMAGE,   /* wrong contents, digest or signature */
} firmware_result_t;

/* FIRMWARE_OK means out describes a newer, installable release */
firmware_result_t firmware_update_check(const firmware_source_t *source,
                                        update_manifest_t *out);

/*
 * Download and verify a release from firmware_update_check() and select it
 * for the next boot. On FIRMWARE_OK the device stays held (device.h) and
 * the caller restarts with device_restart_for_update(); on any error the
 * running firmware stays selected. Settings that exist only as compiled
 * defaults are saved to NVS first, so that the new image keeps them.
 */
firmware_result_t firmware_update_install(const firmware_source_t *source,
                                          const update_manifest_t *release);

const char *firmware_result_name(firmware_result_t result);

#endif

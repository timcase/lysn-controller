#ifndef LYSN_UPDATE_MANIFEST_H
#define LYSN_UPDATE_MANIFEST_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * The firmware release manifest (docs/OTA.md). Plain C with no ESP-IDF
 * dependencies beyond cJSON, so that it can be tested on the host.
 *
 * The manifest is not signed. Nothing in it is trusted to establish
 * authenticity: that is the image signature's job.
 */

#define UPDATE_MANIFEST_FORMAT 1
#define UPDATE_PROJECT "lysn_controller"
#define UPDATE_HARDWARE "waveshare-esp32-s3-touch-lcd-4.3b"
#define UPDATE_CHIP "esp32s3"

#define UPDATE_VERSION_SIZE 32
#define UPDATE_URL_SIZE 256
#define UPDATE_SHA256_SIZE 32

typedef struct {
    char version[UPDATE_VERSION_SIZE];
    char url[UPDATE_URL_SIZE];           /* https only */
    uint32_t size;                       /* of the signed image file */
    uint8_t sha256[UPDATE_SHA256_SIZE];  /* of the signed image file */
    uint32_t settings_schema;
} update_manifest_t;

typedef enum {
    MANIFEST_OK,
    MANIFEST_MALFORMED,     /* not JSON, or a field missing or invalid */
    MANIFEST_UNSUPPORTED,   /* a newer manifest format */
    MANIFEST_INCOMPATIBLE,  /* for another product, board or chip */
} manifest_result_t;

/* out is only meaningful when MANIFEST_OK is returned */
manifest_result_t update_manifest_parse(const char *json, size_t length,
                                        update_manifest_t *out);

/*
 * Compare MAJOR.MINOR.PATCH versions: sets *order to <0, 0 or >0.
 * Returns false if either is not in exactly that form.
 */
bool update_version_compare(const char *a, const char *b, int *order);

#endif

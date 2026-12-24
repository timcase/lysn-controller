#include "update_manifest.h"

#include <string.h>
#include "cJSON.h"

static bool parse_version(const char *text, uint32_t parts[3])
{
    for (int i = 0; i < 3; i++) {
        uint32_t value = 0;
        int digits = 0;

        for (; *text >= '0' && *text <= '9'; text++, digits++) {
            value = value * 10 + (uint32_t)(*text - '0');

            if (value > 65535) {
                return false;
            }
        }

        if (digits == 0 || *text != (i < 2 ? '.' : '\0')) {
            return false;
        }

        if (i < 2) {
            text++;
        }

        parts[i] = value;
    }

    return true;
}

bool update_version_compare(const char *a, const char *b, int *order)
{
    uint32_t x[3];
    uint32_t y[3];

    if (!parse_version(a, x) || !parse_version(b, y)) {
        return false;
    }

    *order = 0;

    for (int i = 0; i < 3 && *order == 0; i++) {
        *order = x[i] < y[i] ? -1 : x[i] > y[i] ? 1 : 0;
    }

    return true;
}

static const char *string_field(const cJSON *root, const char *name)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, name);

    return cJSON_IsString(item) ? item->valuestring : NULL;
}

/* A positive whole number that fits uint32_t */
static bool number_field(const cJSON *root, const char *name,
                         uint32_t *out)
{
    const cJSON *item = cJSON_GetObjectItemCaseSensitive(root, name);

    if (!cJSON_IsNumber(item) || !(item->valuedouble >= 1) ||
        item->valuedouble > UINT32_MAX ||
        item->valuedouble != (double)(uint32_t)item->valuedouble) {
        return false;
    }

    *out = (uint32_t)item->valuedouble;
    return true;
}

static bool hex_digit(char c, uint8_t *value)
{
    if (c >= '0' && c <= '9') {
        *value = c - '0';
    } else if (c >= 'a' && c <= 'f') {
        *value = c - 'a' + 10;
    } else {
        return false;
    }

    return true;
}

static bool parse_sha256(const char *text, uint8_t *out)
{
    if (text == NULL || strlen(text) != 2 * UPDATE_SHA256_SIZE) {
        return false;
    }

    for (int i = 0; i < UPDATE_SHA256_SIZE; i++) {
        uint8_t high;
        uint8_t low;

        if (!hex_digit(text[2 * i], &high) ||
            !hex_digit(text[2 * i + 1], &low)) {
            return false;
        }

        out[i] = (uint8_t)(high << 4 | low);
    }

    return true;
}

static bool valid_url(const char *url)
{
    if (url == NULL || strncmp(url, "https://", 8) != 0 ||
        url[8] == '\0' || strlen(url) >= UPDATE_URL_SIZE) {
        return false;
    }

    for (; *url != '\0'; url++) {
        if (*url < '!' || *url > '~') {
            return false;
        }
    }

    return true;
}

static manifest_result_t read_fields(const cJSON *root,
                                     update_manifest_t *out)
{
    uint32_t format;

    if (!number_field(root, "format", &format)) {
        return MANIFEST_MALFORMED;
    }
    if (format != UPDATE_MANIFEST_FORMAT) {
        return MANIFEST_UNSUPPORTED;
    }

    const char *project = string_field(root, "project");
    const char *hardware = string_field(root, "hardware");
    const char *chip = string_field(root, "chip");

    if (project == NULL || hardware == NULL || chip == NULL) {
        return MANIFEST_MALFORMED;
    }
    if (strcmp(project, UPDATE_PROJECT) != 0 ||
        strcmp(hardware, UPDATE_HARDWARE) != 0 ||
        strcmp(chip, UPDATE_CHIP) != 0) {
        return MANIFEST_INCOMPATIBLE;
    }

    const char *version = string_field(root, "version");
    const char *url = string_field(root, "url");
    int order;

    if (version == NULL || strlen(version) >= UPDATE_VERSION_SIZE ||
        !update_version_compare(version, version, &order) ||
        !valid_url(url) ||
        !number_field(root, "size", &out->size) ||
        !number_field(root, "settings_schema", &out->settings_schema) ||
        !parse_sha256(string_field(root, "sha256"), out->sha256)) {
        return MANIFEST_MALFORMED;
    }

    strcpy(out->version, version);
    strcpy(out->url, url);
    return MANIFEST_OK;
}

manifest_result_t update_manifest_parse(const char *json, size_t length,
                                        update_manifest_t *out)
{
    memset(out, 0, sizeof(*out));

    cJSON *root = cJSON_ParseWithLength(json, length);
    manifest_result_t result = cJSON_IsObject(root)
        ? read_fields(root, out) : MANIFEST_MALFORMED;

    cJSON_Delete(root);
    return result;
}

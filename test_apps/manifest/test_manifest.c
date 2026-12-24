/* Host tests for main/update_manifest.c; run ./run.sh */
#include <stdio.h>
#include <string.h>
#include "update_manifest.h"

static int failures;

#define CHECK(condition)                                          \
    do {                                                          \
        if (!(condition)) {                                       \
            printf("FAIL line %d: %s\n", __LINE__, #condition);   \
            failures++;                                           \
        }                                                         \
    } while (0)

#define SHA \
    "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"

/* A valid manifest with one field replaced; NULL drops it */
static manifest_result_t parse(const char *name, const char *value)
{
    static const char *fields[][2] = {
        { "format", "1" },
        { "project", "\"lysn_controller\"" },
        { "version", "\"1.2.3\"" },
        { "hardware", "\"waveshare-esp32-s3-touch-lcd-4.3b\"" },
        { "chip", "\"esp32s3\"" },
        { "url", "\"https://host/a.bin\"" },
        { "size", "1839104" },
        { "sha256", "\"" SHA "\"" },
        { "settings_schema", "1" },
    };
    char json[1024] = "{";
    update_manifest_t out;

    for (size_t i = 0; i < sizeof(fields) / sizeof(fields[0]); i++) {
        const char *v = fields[i][1];

        if (name != NULL && strcmp(name, fields[i][0]) == 0) {
            v = value;
        }
        if (v != NULL) {
            sprintf(json + strlen(json), "%s\"%s\":%s",
                    strlen(json) > 1 ? "," : "", fields[i][0], v);
        }
    }

    strcat(json, "}");
    return update_manifest_parse(json, strlen(json), &out);
}

static int compare(const char *a, const char *b)
{
    int order = 99;

    return update_version_compare(a, b, &order) ? order : 99;
}

int main(void)
{
    CHECK(parse(NULL, NULL) == MANIFEST_OK);

    static const char *names[] = {
        "format", "project", "version", "hardware", "chip", "url",
        "size", "sha256", "settings_schema",
    };

    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        CHECK(parse(names[i], NULL) == MANIFEST_MALFORMED);
        CHECK(parse(names[i], "true") == MANIFEST_MALFORMED);
    }

    CHECK(parse("format", "2") == MANIFEST_UNSUPPORTED);
    CHECK(parse("project", "\"other\"") == MANIFEST_INCOMPATIBLE);
    CHECK(parse("hardware", "\"other\"") == MANIFEST_INCOMPATIBLE);
    CHECK(parse("chip", "\"esp32\"") == MANIFEST_INCOMPATIBLE);
    CHECK(parse("url", "\"http://host/a.bin\"") == MANIFEST_MALFORMED);
    CHECK(parse("url", "\"https://\"") == MANIFEST_MALFORMED);
    CHECK(parse("url", "\"https://a b\"") == MANIFEST_MALFORMED);
    CHECK(parse("size", "0") == MANIFEST_MALFORMED);
    CHECK(parse("size", "-1") == MANIFEST_MALFORMED);
    CHECK(parse("size", "1.5") == MANIFEST_MALFORMED);
    CHECK(parse("size", "4294967296") == MANIFEST_MALFORMED);
    CHECK(parse("sha256", "\"abc\"") == MANIFEST_MALFORMED);
    CHECK(parse("version", "\"1.2\"") == MANIFEST_MALFORMED);
    CHECK(parse("version", "\"1.2.3-rc1\"") == MANIFEST_MALFORMED);

    update_manifest_t out;

    CHECK(update_manifest_parse("[1]", 3, &out) == MANIFEST_MALFORMED);
    CHECK(update_manifest_parse("{", 1, &out) == MANIFEST_MALFORMED);
    CHECK(update_manifest_parse("", 0, &out) == MANIFEST_MALFORMED);

    CHECK(compare("1.2.3", "1.2.3") == 0);
    CHECK(compare("1.2.4", "1.2.3") == 1);
    CHECK(compare("1.10.0", "1.9.9") == 1);
    CHECK(compare("0.9.0", "1.0.0") == -1);
    CHECK(compare("6a676d8", "1.0.0") == 99);
    CHECK(compare("1.0.0", "1.0.65536") == 99);
    CHECK(compare("1..0", "1.0.0") == 99);
    CHECK(compare("1.0.0.0", "1.0.0") == 99);

    puts(failures == 0 ? "ALL TESTS PASSED" : "TESTS FAILED");
    return failures != 0;
}

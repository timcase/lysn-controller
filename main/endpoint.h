#ifndef LYSN_ENDPOINT_H
#define LYSN_ENDPOINT_H

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

/*
 * Join a server's base URL and an API path that starts with '/', ignoring
 * any trailing slashes on the base. Returns false, leaving out empty, if
 * the result doesn't fit: a truncated URL could name something else.
 */
static inline bool endpoint_build(
    char *out,
    size_t size,
    const char *base,
    const char *path)
{
    size_t length = strlen(base);

    while (length > 0 && base[length - 1] == '/') {
        length--;
    }

    int written = snprintf(out, size, "%.*s%s", (int)length, base, path);

    if (written < 0 || (size_t)written >= size) {
        if (size > 0) {
            out[0] = '\0';
        }
        return false;
    }

    return true;
}

#endif

#ifndef LYSN_ARTWORK_H
#define LYSN_ARTWORK_H

#include <stdbool.h>
#include "lvgl.h"

/* False if the service could not be started */
bool artwork_init(void);

bool artwork_request(const char *url);
bool artwork_prefetch(const char *url);

bool artwork_get(const char *url, lv_img_dsc_t *image);

#endif

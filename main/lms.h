#ifndef LYSN_LMS_H
#define LYSN_LMS_H

#include <stdbool.h>

void lms_init(void);
bool lms_player_ready(void);
const char *lms_player_id(void);

#endif

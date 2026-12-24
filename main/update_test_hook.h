#ifndef LYSN_UPDATE_TEST_HOOK_H
#define LYSN_UPDATE_TEST_HOOK_H

#include <stdbool.h>

/* TEST ONLY: built when CONFIG_LYSN_OTA_TEST_HOOK is set */
bool update_test_hook_start(void);

#endif

#ifndef LYSN_UPDATE_TEST_HOOK_H
#define LYSN_UPDATE_TEST_HOOK_H

#include <stdbool.h>

/* TEST ONLY: built when CONFIG_LYSN_OTA_TEST_HOOK is set */
bool update_test_hook_start(void);

/* Let the console tap the screen; call between ui setup and display_init */
void update_test_hook_touch(void);

#endif

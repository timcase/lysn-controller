#ifndef LYSN_DEVICE_H
#define LYSN_DEVICE_H

#include <stdbool.h>
#include "esp_err.h"

/* Restarting and resetting the controller */

/*
 * While held, restart and factory reset are refused: interrupting an
 * update would waste it, or roll back firmware that is still being
 * checked. Holds nest, and are safe from any task.
 */
void device_hold(void);
void device_release(void);
bool device_held(void);

/*
 * Restart after a delay long enough to read a confirmation. Returns
 * false, without restarting, if the restart can't be scheduled. Saved
 * settings are not touched. Also returns false while held.
 */
bool device_restart(void);

/* For the updater, which holds the device until it restarts */
bool device_restart_for_update(void);

/*
 * Delete the saved settings and the Wi-Fi driver's own copy of the
 * network, leaving other NVS namespaces alone. The defaults apply from
 * the next restart, which is left to the caller and must only follow
 * ESP_OK. After an error the settings may already be reset; calling
 * again is safe. Requires settings_init() and an initialized Wi-Fi
 * driver. Returns ESP_ERR_INVALID_STATE, changing nothing, while held.
 *
 * This is not secure erasure: deleted values stay readable in flash
 * until NVS happens to reuse their pages.
 */
esp_err_t device_factory_reset(void);

#endif

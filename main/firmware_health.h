#ifndef LYSN_FIRMWARE_HEALTH_H
#define LYSN_FIRMWARE_HEALTH_H

#include <stdbool.h>

/*
 * Decides whether to keep a newly installed image. Only an image on its
 * first boot after an update is judged; otherwise these do nothing.
 * The device is held (device.h) until the image is accepted.
 *
 * Acceptance needs no network. A crash, watchdog reset or power loss
 * before acceptance makes the bootloader return to the previous image.
 */

/* Call first in app_main: starts the deadline, which also covers hangs */
void firmware_health_begin(void);

/*
 * Call once startup is complete, saying whether every service started.
 * Accepts the image after a period of healthy running, or rolls back.
 */
void firmware_health_start(bool services_ok);

#endif

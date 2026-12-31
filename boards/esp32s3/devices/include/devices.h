#ifndef DEVICES_H
#define DEVICES_H

/* The devices' side of the board interface. By the project's configuration it
 * is the radio, or a radio that only listens (no_radio.c), or for the emulator made-up devices
 * (pretend_devices.c) or the radio's code on a made-up chip (pretend_chip.c). */

#include "bridge_manage.h"

#include <stddef.h>
#include <stdint.h>

/* Once, before the bridge's task calls any of the board interface. */
void devices_start(void);

/* Called once a pass from the bridge's task. */
void devices_poll(uint32_t now_ms);

/* What is known of the bridge's identity: serial, can_generate and is_generated. And
 * receives_only. */
void devices_info_get(struct bridge_info *out);

#endif

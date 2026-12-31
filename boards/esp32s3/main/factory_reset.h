#ifndef FACTORY_RESET_H
#define FACTORY_RESET_H

/* The factory reset (docs/config-page.md, "The factory reset"). It is noted, the board restarts,
 * and all is erased before anything has read it. A reset that a power cut stopped goes on at the
 * next start, down to the last step. */

#include <stdbool.h>
#include <stdint.h>

/* At the start, before anything but the settings storage is read. */
void factory_reset_run(void);

/* Notes it, for a restart a moment later. False while a restart starts another image, which may not
 * know the note, or if it could not be noted. In the bridge's task. */
bool factory_reset_ask(uint8_t keep); /* BRIDGE_KEEP_, bridge_manage.h */
bool factory_reset_is_asked(void);    /* the restart for it is near: no update may end now */
void factory_reset_poll(uint32_t now_ms);

#endif

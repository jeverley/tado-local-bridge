#ifndef BOARD_IDENTITY_H
#define BOARD_IDENTITY_H

#include <stdint.h>

/* Once a pass from the bridge's task: the restart after a new identity. */
void board_identity_poll(uint32_t now_ms);

#endif

#ifndef PRESS_H
#define PRESS_H

/* What a press of the board's one button means, by how long it was held. Each acts once the button
 * is let go, as the BOOT button held at a start starts the loader instead. It knows no hardware.
 * Host test tests/host/test_press.c. */

#include "button.h"

#include <stdint.h>

#define PRESS_POLL_MS  10u
#define PRESS_SHORT_MS 1000u  /* a longer one is none, as on the IB01 */
#define PRESS_SETUP_MS 10000u /* from here it opens the Wi-Fi setup; 1 to 10 s: nothing yet */
#define PRESS_RESET_MS 20000u /* and from here it is the factory reset, as on the IB01 */

enum press { PRESS_NONE, PRESS_SHORT, PRESS_SETUP, PRESS_RESET };

/* Every PRESS_POLL_MS. b: from button_init(b, true), so a button held since the start does nothing.
 */
enum press press_poll(struct button *b, bool down);
/* What it would be if it was let go now: for the light and the screen. */
enum press press_now(const struct button *b);
/* The light meanwhile. Slow flashing: the setup. Fast: the reset is near. Steady: the reset. */
enum button_led press_led(const struct button *b);

#endif

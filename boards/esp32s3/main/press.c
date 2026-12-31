/* The board's button (press.h). */
#include "press.h"

enum press press_now(const struct button *b) {
    const uint32_t ms = b->held * PRESS_POLL_MS;
    return !b->state || !b->hold_ok ? PRESS_NONE
           : ms >= PRESS_RESET_MS   ? PRESS_RESET
           : ms >= PRESS_SETUP_MS   ? PRESS_SETUP
           : ms < PRESS_SHORT_MS    ? PRESS_SHORT
                                    : PRESS_NONE;
}

enum press press_poll(struct button *b, bool down) {
    const enum press was = press_now(b);
    const unsigned   ev  = button_poll(b, down, PRESS_RESET_MS / PRESS_POLL_MS);
    return (ev & BUTTON_RELEASE) != 0 ? was : PRESS_NONE;
}

enum button_led press_led(const struct button *b) {
    return press_now(b) == PRESS_RESET ? BUTTON_LED_ON
                                       : button_two_poll(b,
                                                         PRESS_POLL_MS,
                                                         PRESS_SETUP_MS / PRESS_POLL_MS,
                                                         PRESS_RESET_MS / PRESS_POLL_MS);
}

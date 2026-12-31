/* The one button of an ESP32-S3 board (boards/esp32s3/main/press.h). */
#include "test.h"

#include "press.h"

static struct button b;

/* The press's outcome, and how many outcomes came on the way. */
static enum press hold(uint32_t ms) {
    enum press got = PRESS_NONE;
    for (uint32_t t = 0; t < ms; t += PRESS_POLL_MS) {
        CHECK_EQ(press_poll(&b, true), PRESS_NONE); /* nothing before it is let go */
    }
    for (unsigned i = 0; i < 10u; i++) {
        const enum press p = press_poll(&b, false);
        CHECK(p == PRESS_NONE || got == PRESS_NONE);
        got = p != PRESS_NONE ? p : got;
    }
    CHECK_EQ(press_now(&b), PRESS_NONE);
    return got;
}

static void test_times(void) {
    /* 30 ms go to the debouncing. */
    static const struct {
        uint32_t   ms;
        enum press is;
    } T[] = {{20, PRESS_NONE},
             {100, PRESS_SHORT},
             {900, PRESS_SHORT},
             {1100, PRESS_NONE},
             {9900, PRESS_NONE},
             {10100, PRESS_SETUP},
             {19900, PRESS_SETUP},
             {20100, PRESS_RESET},
             {60000, PRESS_RESET}};
    button_init(&b, true);
    (void)hold(0);
    for (unsigned i = 0; i < sizeof T / sizeof T[0]; i++) {
        CHECK_EQ(hold(T[i].ms), T[i].is);
    }
    /* Held since the start: nothing, however long. The next press counts. */
    button_init(&b, true);
    CHECK_EQ(hold(60000), PRESS_NONE);
    CHECK_EQ(hold(20100), PRESS_RESET);
}

static void test_light(void) {
    unsigned on = 0, changes = 0;
    button_init(&b, true);
    (void)hold(0);
    enum button_led was = BUTTON_LED_NORMAL;
    for (uint32_t t = 0; t < 25000u; t += PRESS_POLL_MS) {
        (void)press_poll(&b, true);
        const enum button_led led = press_led(&b);
        CHECK(t >= PRESS_SETUP_MS || led == BUTTON_LED_NORMAL);
        CHECK(t < PRESS_SETUP_MS + 50u || led != BUTTON_LED_NORMAL);
        CHECK(t < PRESS_RESET_MS + 50u || led == BUTTON_LED_ON);
        CHECK((press_now(&b) == PRESS_RESET) == (b.held * PRESS_POLL_MS >= PRESS_RESET_MS));
        changes += led != was;
        on += led == BUTTON_LED_ON;
        was = led;
    }
    CHECK(changes > 12u + 25u && on > 500u);
}

int main(void) {
    test_times();
    test_light();
    return TEST_REPORT("test_press");
}

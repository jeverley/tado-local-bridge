/* The button and the light of the config page (bridge/include/config_page.h): a pin
 * each, or none (Kconfig.projbuild). */
#include "config_page.h"
#include "factory_reset.h"
#include "network.h"
#include "press.h"
#include "screen.h"
#include "settings.h"

#include "driver/gpio.h"
#include "sdkconfig.h"

#define BUTTON CONFIG_BRIDGE_CONFIG_BUTTON
#define LIGHT  CONFIG_BRIDGE_CONFIG_LIGHT

static struct button button;

void config_button_start(void) {
    button_init(&button, true);
#if BUTTON >= 0
    const gpio_config_t in = {
        .pin_bit_mask = BIT64(BUTTON), .mode = GPIO_MODE_INPUT, .pull_up_en = GPIO_PULLUP_ENABLE};
    ESP_ERROR_CHECK(gpio_config(&in));
#endif
#if LIGHT >= 0
    const gpio_config_t out = {.pin_bit_mask = BIT64(LIGHT), .mode = GPIO_MODE_OUTPUT};
    ESP_ERROR_CHECK(gpio_config(&out));
#endif
}

#if CONFIG_BRIDGE_NETWORK_EMULATOR
/* The emulator has no button. */
static void press_when_asked(uint32_t now_ms) {
    static bool     asked;
    static uint32_t since;
    if (!asked && config_page_light_is_on(now_ms)) {
        asked = true;
        since = now_ms;
    } else if (asked && now_ms - since >= 3000u) {
        asked = false;
        config_page_press();
    }
}
#endif

void config_button_poll(uint32_t now_ms) {
#if CONFIG_BRIDGE_NETWORK_EMULATOR
    press_when_asked(now_ms);
#endif
#if BUTTON >= 0
    static uint32_t last_ms, restart_from_ms;
    static bool     restarts;
    if (restarts) {
        settings_restart(now_ms, restart_from_ms);
        return;
    }
    if (now_ms - last_ms >= PRESS_POLL_MS) {
        last_ms = now_ms;
        switch (press_poll(&button, gpio_get_level(BUTTON) == 0)) {
            case PRESS_SHORT:
                config_page_press();
                screen_wake();
                break;
            case PRESS_SETUP:
                settings_setup_ask();
                restarts        = true;
                restart_from_ms = now_ms;
                break;
            case PRESS_RESET: /* it cannot ask whether the Wi-Fi details are to stay */
                (void)factory_reset_ask(false);
                break;
            default:
                break;
        }
    }
#endif
#if LIGHT >= 0
    const enum button_led led = press_led(&button);
    (void)gpio_set_level(
        LIGHT, led == BUTTON_LED_NORMAL ? config_page_light_is_on(now_ms) : led == BUTTON_LED_ON);
#endif
}

enum press config_button_now(void) {
    return press_now(&button);
}

/* The amplifier of Heltec's WiFi LoRa 32 V4 (sx1262_board.h; docs/boards/esp32s3/sx1262.md, "The
 * V4's amplifier"). Nothing here has run on a real board. */
#include "sx1262_board.h"

#include "log.h"
#include "timebase.h"

#include "driver/gpio.h"
#include "driver/rtc_io.h"
#include "hal/gpio_ll.h"

/* It is between the chip and the antenna, for both ways: a GC1109 on version 4.2 and a
 * KCT8103L on 4.3. The first two pins switch it on. The other two stay low, and with them low
 * neither amplifies a transmission: GAIN is the GC1109's alone, WAY the KCT8103L's, which only
 * receives while it is low. The same levels do for both, so one image fits both boards. */
#define PIN_AMP_POWER GPIO_NUM_7
#define PIN_AMP_ON    GPIO_NUM_2
#define PIN_AMP_GAIN  GPIO_NUM_46
#define PIN_AMP_WAY   GPIO_NUM_5
#define AMP_START_US  2000u

#if RADIO_TX_ALLOWED
static bool is_4_3;
#endif

void board_antenna_start(void) {
    /* Without power, then the pins are switched on. */
    gpio_ll_set_level(&GPIO, PIN_AMP_GAIN, 0);
    gpio_ll_set_level(&GPIO, PIN_AMP_WAY, 0);
    gpio_ll_set_level(&GPIO, PIN_AMP_POWER, 0);
    gpio_ll_set_level(&GPIO, PIN_AMP_ON, 0);
    const gpio_config_t out = {.pin_bit_mask =
                                   BIT64(PIN_AMP_GAIN) | BIT64(PIN_AMP_WAY) | BIT64(PIN_AMP_POWER),
                               .mode = GPIO_MODE_OUTPUT};
    gpio_config_t       amp = {.pin_bit_mask = BIT64(PIN_AMP_ON), .mode = GPIO_MODE_INPUT};
    ESP_ERROR_CHECK(gpio_config(&out));
    ESP_ERROR_CHECK(gpio_config(&amp));
    /* The software that the board came with may have locked these for its sleep, and a restart
     * alone may not free them. */
    ESP_ERROR_CHECK(rtc_gpio_hold_dis(PIN_AMP_WAY));
    ESP_ERROR_CHECK(rtc_gpio_hold_dis(PIN_AMP_ON));
    ESP_ERROR_CHECK(rtc_gpio_hold_dis(PIN_AMP_POWER));
    /* Its power stays on from here. Which it is, for the log alone: by itself the GC1109 holds the
     * pin low, and the KCT8103L high, which receives meanwhile. */
    gpio_ll_set_level(&GPIO, PIN_AMP_POWER, 1);
    delay_us(AMP_START_US);
    const bool is_high = gpio_ll_get_level(&GPIO, PIN_AMP_ON) != 0;
    LOG("board: amplifier %s", is_high ? "KCT8103L, version 4.3" : "GC1109, version 4.2, or none");
#if RADIO_TX_ALLOWED
    is_4_3 = is_high;
#endif
    amp.mode = GPIO_MODE_OUTPUT;
    ESP_ERROR_CHECK(gpio_config(&amp));
}

void board_antenna_receives(bool on) {
    gpio_ll_set_level(&GPIO, PIN_AMP_ON, on ? 1 : 0);
}

#if RADIO_TX_ALLOWED
/* The chip's own pin DIO2 turns either amplifier to sending. The KCT8103L needs WAY as well, and
 * then amplifies. The GC1109 sends past its amplifier while GAIN is low, so nothing is to be done.
 */
void board_antenna_sends(bool on) {
    gpio_ll_set_level(&GPIO, PIN_AMP_WAY, on && is_4_3 ? 1 : 0);
}
#endif

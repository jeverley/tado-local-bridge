/* The SX1262 (sx1262.h). "DS" is Semtech's SX1261/2 datasheet, revision 1.2. */
#include "sx1262.h"

#include "log.h"
#include "phy.h"
#include "spi1.h"
#include "timebase.h"

#include "sx126x.h"
#include "sx126x_hal.h"
#include "sx126x_regs.h"

#include <string.h>

/* The longest step is a calibration of 3.5 ms (DS p. 75), after 5 ms for the clock. */
#define BUSY_MAX_US 20000u
#define RESET_US    200u  /* "typically 100 us" (DS p. 50) */
#define BUFFER      256u  /* the chip's; it goes round */
#define LEN_MAX     0x80u /* the longest frame, as on the CC110L (PKTLEN_MAX) */
/* How the board's clock is fed: a TCXO that the chip powers from DIO3
 * (docs/boards/esp32s3/sx1262.md, "Hardware"). 5 ms for it to settle, in steps of 15.625 us. */
#define TCXO_VOLTS SX126X_TCXO_CTRL_1_8V
#define TCXO_STEPS 320u
#define FREQ_REG   0x088Bu /* four bytes; not in the datasheet nor in Semtech's driver */

/* --- Commands ----------------------------------------------------------------------------- */
/* Everything that may go to the chip: to stand by, receive and calibrate, the set-up, to forget
 * events and errors, and to read. Not here, so refused: 83, D1 and D2, which send, and what is not
 * used. An image that may send also fills the buffer, and tells the chip where to rest and to
 * switch the antenna. */
static const uint8_t allowed[] = {0x80, 0x82, 0x89, 0x98, 0x86, 0x8A, 0x8B, 0x8C,
                                  0x8E, 0x8F, 0x95, 0x97, 0x08, 0x0D, 0x02, 0x07,
                                  0x12, 0x13, 0x14, 0x15, 0x17, 0x1D, 0x1E, 0xC0,
#if RADIO_TX_ALLOWED
                                  0x0E, 0x93, 0x9D
#endif
};

#if RADIO_TX_ALLOWED
/* --- Transmit guard ------------------------------------------------------------------------- */
#define SEND   0x83u
#define SEND_N 4u

/* "Send" passes only while the guard is open, only as the very command it was opened for, and once.
 * sx1262_send() alone opens it. The rest is what the chip was told last, noted from the commands
 * themselves as they go out. */
static struct {
    bool     open;
    uint8_t  command[SEND_N];
    uint32_t freq_steps;
    bool     freq_new; /* told since the last frame */
    int8_t   power;
    bool     power_told, amplifier_told; /* since then too */
} guard;

/* The chip's amplifier at its least: DS table 13-21 and p. 84. */
static const uint8_t amplifier[4] = {0x02, 0x02, 0x00, 0x01};

static bool guard_passes(const uint8_t *command, uint16_t n) {
    const bool ok = guard.open && n == SEND_N && memcmp(command, guard.command, SEND_N) == 0;
    guard.open    = false;
    return ok;
}

static void guard_note(const uint8_t *c, uint16_t n) {
    if (c[0] == 0x86 && n == 5) {
        guard.freq_steps = (uint32_t)c[1] << 24 | (uint32_t)c[2] << 16 | (uint32_t)c[3] << 8 | c[4];
        guard.freq_new   = true;
    } else if (c[0] == 0x8E && n == 3) {
        guard.power      = (int8_t)c[1];
        guard.power_told = true;
    } else if (c[0] == 0x95 && n == 5) {
        guard.amplifier_told = memcmp(c + 1, amplifier, sizeof amplifier) == 0;
    } else if (c[0] == SEND || c[0] == 0x8A) {
        guard.freq_new = guard.power_told = guard.amplifier_told = false;
    }
}
#else
#define SEND               0x83u
#define guard_passes(c, n) false
#define guard_note(c, n)   ((void)0)
#endif

static bool may_go(const uint8_t *command, uint16_t n) {
    return n != 0
           && (command[0] == SEND ? guard_passes(command, n)
                                  : memchr(allowed, command[0], sizeof allowed) != NULL);
}

/* Waits until the chip can take a command. BUSY rises up to 0.6 us after one (DS p. 52). */
static bool wait_ready(void) {
    delay_us(1);
    const uint32_t start = timebase_us();
    while (sx1262_board_is_busy()) {
        if (timebase_us() - start > BUSY_MAX_US) {
            return false;
        }
    }
    return true;
}

static bool begin(const uint8_t *command, uint16_t n) {
    if (!may_go(command, n)) {
        return false;
    }
    /* BUSY rises by itself too, when something comes in (DS p. 53), and that starts our interrupt.
     * Once the bus is ours no interrupt comes between this look and the command. */
    for (bool ready = false; !ready;) {
        if (!wait_ready()) {
            return false;
        }
        spi1_select(SPI1_DEV_RADIO);
        ready = !sx1262_board_is_busy();
        if (!ready) {
            spi1_deselect(SPI1_DEV_RADIO);
        }
    }
    for (uint16_t i = 0; i < n; i++) {
        (void)spi1_xfer(command[i]);
    }
    guard_note(command, n);
    return true;
}

sx126x_hal_status_t sx126x_hal_write(
    const void *ctx, const uint8_t *command, uint16_t n, const uint8_t *data, uint16_t data_n) {
    (void)ctx;
    if (!begin(command, n)) {
        return SX126X_HAL_STATUS_ERROR;
    }
    for (uint16_t i = 0; i < data_n; i++) {
        (void)spi1_xfer(data[i]);
    }
    spi1_deselect(SPI1_DEV_RADIO);
    return SX126X_HAL_STATUS_OK;
}

sx126x_hal_status_t sx126x_hal_read(
    const void *ctx, const uint8_t *command, uint16_t n, uint8_t *data, uint16_t data_n) {
    (void)ctx;
    if (!begin(command, n)) {
        return SX126X_HAL_STATUS_ERROR;
    }
    spi1_read(data, data_n);
    spi1_deselect(SPI1_DEV_RADIO);
    return SX126X_HAL_STATUS_OK;
}

sx126x_hal_status_t sx126x_hal_reset(const void *ctx) {
    (void)ctx;
    sx1262_board_reset(true);
    delay_us(RESET_US);
    sx1262_board_reset(false);
    delay_us(RESET_US); /* until it shows that it is busy */
    return wait_ready() ? SX126X_HAL_STATUS_OK : SX126X_HAL_STATUS_ERROR;
}

sx126x_hal_status_t sx126x_hal_wakeup(const void *ctx) {
    (void)ctx; /* it never sleeps */
    return SX126X_HAL_STATUS_OK;
}

/* --- Set-up ------------------------------------------------------------------------------- */
static const uint8_t sync_word[8] = {0xD3, 0x91, 0xD3, 0x91}; /* docs/radio.md, "PHY" */
static const uint8_t checksum[4]  = {0xFF, 0xFF, 0x80, 0x05}; /* its start and polynomial */
static uint32_t      freq_steps;
static bool          may_send;        /* it was set up for sending */
static bool          freq_reads_back; /* its registers have told the frequency, at some set-up */

/* After each step of the set-up: a wrong bit has not made something else of it, such as "send". */
static bool stands_by(void) {
    sx126x_chip_status_t s;
    return sx126x_get_status(NULL, &s) == SX126X_STATUS_OK
           && s.chip_mode == SX126X_CHIP_MODE_STBY_RC;
}

static bool has_no_error(void) {
    sx126x_errors_mask_t e;
    return sx126x_get_device_errors(NULL, &e) == SX126X_STATUS_OK && e == 0;
}

#if RADIO_TX_ALLOWED
/* Before each frame: a wrong bit makes "power" (8E) of the commands for length, frequency and
 * buffer, and the chip cannot be asked for its power. */
static bool power_set(void) {
    const sx126x_pa_cfg_params_t pa = {
        .pa_duty_cycle = amplifier[0], .hp_max = amplifier[1], .pa_lut = amplifier[3]};
    return sx126x_set_pa_cfg(NULL, &pa) == SX126X_STATUS_OK
           && sx126x_set_tx_params(NULL, (int8_t)sx1262_board_power(), SX126X_RAMP_40_US)
                  == SX126X_STATUS_OK;
}
#endif

/* n: the longest frame to receive, or the length of the one to send. */
static bool length_set(uint8_t n) {
    const sx126x_pkt_params_gfsk_t pkt = {
        .preamble_len_in_bits  = 32,
        .preamble_detector     = SX126X_GFSK_PREAMBLE_DETECTOR_MIN_16BITS,
        .sync_word_len_in_bits = 32,
        .address_filtering     = SX126X_GFSK_ADDRESS_FILTERING_DISABLE,
        .header_type           = SX126X_GFSK_PKT_VAR_LEN,
        .pld_len_in_bytes      = n,
        .crc_type              = SX126X_GFSK_CRC_2_BYTES,
        .dc_free               = SX126X_GFSK_DC_FREE_OFF};
    return sx126x_set_gfsk_pkt_params(NULL, &pkt) == SX126X_STATUS_OK;
}

/* In the order of DS p. 100. In an image that only listens DIO2 stays as it is after a reset, low:
 * it would switch the antenna to a transmission. */
static bool set_up(uint32_t hz) {
    /* The least that the chip's amplifier can: DS table 13-21 and p. 84. */
    const sx126x_pa_cfg_params_t   pa  = {.pa_duty_cycle = 2, .hp_max = 2, .pa_lut = 1};
    const sx126x_mod_params_gfsk_t mod = {.br_in_bps    = 49988,
                                          .fdev_in_hz   = 25390,
                                          .pulse_shape  = SX126X_GFSK_PULSE_SHAPE_BT_05,
                                          .bw_dsb_param = SX126X_GFSK_BW_156200};
    const uint16_t                 irqs =
        SX1262_SYNC | SX1262_FRAME | (may_send ? SX1262_SENT | SX1262_TIMEOUT : 0);
    freq_steps = sx126x_convert_freq_in_hz_to_pll_step(hz);
#define DO(call)                                          \
    do {                                                  \
        if ((call) != SX126X_STATUS_OK || !stands_by()) { \
            return false;                                 \
        }                                                 \
    } while (0)
    DO(sx126x_set_standby(NULL, SX126X_STANDBY_CFG_RC));
    /* The chip has calibrated itself without the clock, which is expected (DS p. 57, 82). */
    DO(sx126x_set_dio3_as_tcxo_ctrl(NULL, TCXO_VOLTS, TCXO_STEPS));
    DO(sx126x_clear_device_errors(NULL));
    DO(sx126x_cal(NULL, SX126X_CAL_ALL));
    DO(sx126x_cal_img(NULL, 0xD7, 0xDB)); /* 863 to 870 MHz (DS table 9-2) */
    DO(sx126x_set_pkt_type(NULL, SX126X_PKT_TYPE_GFSK));
    DO(sx126x_set_pa_cfg(NULL, &pa));
#if RADIO_TX_ALLOWED
    if (may_send) {
        DO(sx126x_set_tx_params(NULL, (int8_t)sx1262_board_power(), SX126X_RAMP_40_US));
        DO(sx126x_set_dio2_as_rf_sw_ctrl(NULL, true));
        /* Its clock is off in the other rest state, and takes 5 ms to come back. */
        DO(sx126x_set_rx_tx_fallback_mode(NULL, SX126X_FALLBACK_STDBY_XOSC));
    }
#endif
    if (!may_send) { /* the least, though nothing is sent */
        DO(sx126x_set_tx_params(NULL, -9, SX126X_RAMP_200_US));
    }
    DO(sx126x_set_rf_freq_in_pll_steps(NULL, freq_steps));
    DO(sx126x_set_buffer_base_address(NULL, 0, 0));
    DO(sx126x_set_gfsk_mod_params(NULL, &mod));
    DO(length_set(LEN_MAX) ? SX126X_STATUS_OK : SX126X_STATUS_ERROR);
    DO(sx126x_set_gfsk_sync_word(NULL, sync_word, 4));
    DO(sx126x_write_register(NULL, SX126X_REG_CRCSEEDBASEADDRESS, checksum, sizeof checksum));
    DO(sx126x_cfg_rx_boosted(NULL, true)); /* hears more, for a little more power */
    DO(sx126x_set_dio_irq_params(NULL, irqs, irqs, 0, 0));
#undef DO
    return sx126x_set_rx_with_timeout_in_rtc_step(NULL, SX126X_RX_CONTINUOUS) == SX126X_STATUS_OK;
}
_Static_assert(SX126X_REG_CRCPOLYBASEADDRESS == SX126X_REG_CRCSEEDBASEADDRESS + 2, "checksum[]");
_Static_assert(SX1262_SYNC == (int)SX126X_IRQ_SYNC_WORD_VALID
                   && SX1262_FRAME == (int)SX126X_IRQ_RX_DONE,
               "the chip's own bits (DS table 13-29)");
_Static_assert(SX1262_SENT == (int)SX126X_IRQ_TX_DONE && SX1262_TIMEOUT == (int)SX126X_IRQ_TIMEOUT,
               "and these");

bool sx1262_start(uint32_t hz, bool sends) {
    uint32_t set = 0, back = 0;
    if (sends && !RADIO_TX_ALLOWED) {
        return false;
    }
    may_send = sends;
    bool ok  = sx126x_hal_reset(NULL) == SX126X_HAL_STATUS_OK && set_up(hz) && sx1262_is_well();
    /* Once it has read back it always does: from then on a difference is a wrong frequency. */
    const bool same = ok && sx1262_frequency_get(&set, &back) && set == back;
    if (ok && !same && freq_reads_back) {
        ok = false;
        LOG("sx1262: frequency set to %08lx, reads back %08lx, and it did read back before",
            (unsigned long)set,
            (unsigned long)back);
    }
    freq_reads_back = freq_reads_back || same;
    ok              = sx1262_is_receiving() && ok;
    if (!ok) {
        sx1262_stop();
    }
    return ok;
}

void sx1262_stop(void) {
    sx1262_board_reset(true);
#if RADIO_TX_ALLOWED
    memset(&guard, 0, sizeof guard);
#endif
}

bool sx1262_mode_get(enum sx1262_mode *mode) {
    sx126x_chip_status_t s;
    if (sx126x_get_status(NULL, &s) != SX126X_STATUS_OK) {
        return false;
    }
    *mode = s.chip_mode == SX126X_CHIP_MODE_RX          ? SX1262_RECEIVES
            : s.chip_mode == SX126X_CHIP_MODE_TX        ? SX1262_SENDS
            : s.chip_mode == SX126X_CHIP_MODE_STBY_XOSC ? SX1262_RESTS
                                                        : SX1262_ELSE;
    return true;
}

bool sx1262_is_receiving(void) {
    sx126x_chip_status_t s;
    const bool           known = sx126x_get_status(NULL, &s) == SX126X_STATUS_OK;
    if (known && s.chip_mode == SX126X_CHIP_MODE_RX) {
        return true;
    }
    sx1262_stop();
    if (known) {
        LOG("sx1262: in mode %u%s, stopped",
            (unsigned)s.chip_mode,
            s.chip_mode == SX126X_CHIP_MODE_TX ? ", sending" : "");
    }
    return false;
}

bool sx1262_is_well(void) {
    uint8_t back[sizeof sync_word + sizeof checksum], gain;
    _Static_assert(SX126X_REG_SYNCWORDBASEADDRESS == SX126X_REG_CRCSEEDBASEADDRESS + 4, "back[]");
    return sx126x_read_register(NULL, SX126X_REG_CRCSEEDBASEADDRESS, back, sizeof back)
               == SX126X_STATUS_OK
           && memcmp(back, checksum, sizeof checksum) == 0
           && memcmp(back + sizeof checksum, sync_word, sizeof sync_word) == 0
           && sx126x_read_register(NULL, SX126X_REG_RXGAIN, &gain, 1) == SX126X_STATUS_OK
           && gain == 0x96u && has_no_error();
}

/* --- Frames ------------------------------------------------------------------------------- */
bool sx1262_events_get(uint16_t *events) {
    return sx126x_get_irq_status(NULL, events) == SX126X_STATUS_OK;
}
bool sx1262_events_take(uint16_t *events) {
    return sx126x_get_and_clear_irq_status(NULL, events) == SX126X_STATUS_OK;
}

bool sx1262_frame_get(struct sx1262_frame *out) {
    sx126x_rx_buffer_status_t where;
    sx126x_pkt_status_gfsk_t  how;
    if (sx126x_get_rx_buffer_status(NULL, &where) != SX126X_STATUS_OK
        || sx126x_get_gfsk_pkt_status(NULL, &how) != SX126X_STATUS_OK) {
        return false;
    }
    *out = (struct sx1262_frame){
        .len = where.pld_len_in_bytes,
        .at  = where.buffer_start_pointer,
        /* Of this frame, while the event of that name may be another one's. */
        .crc_ok = !how.rx_status.crc_error,
        .dbm    = how.rssi_avg};
    return true;
}

bool sx1262_frame_read(const struct sx1262_frame *f, unsigned from, uint8_t *out, size_t n) {
    while (n != 0) {
        const unsigned at   = (f->at + from) % BUFFER;
        const size_t   part = n < BUFFER - at ? n : BUFFER - at;
        if (sx126x_read_buffer(NULL, (uint8_t)at, out, (uint8_t)part) != SX126X_STATUS_OK) {
            return false;
        }
        out += part;
        from += (unsigned)part;
        n -= part;
    }
    return true;
}

bool sx1262_signal_get(int16_t *dbm) {
    return sx126x_get_rssi_inst(NULL, dbm) == SX126X_STATUS_OK;
}

bool sx1262_frequency_get(uint32_t *set, uint32_t *back) {
    uint8_t b[4];
    if (sx126x_read_register(NULL, FREQ_REG, b, sizeof b) != SX126X_STATUS_OK) {
        return false;
    }
    *set  = freq_steps;
    *back = (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
    return true;
}

bool sx1262_is_tuned(void) {
    uint32_t set, back;
    return !freq_reads_back || (sx1262_frequency_get(&set, &back) && set == back);
}

#if RADIO_TX_ALLOWED
/* --- Sending ------------------------------------------------------------------------------ */
bool sx1262_load(uint8_t at, const uint8_t *frame, size_t n) {
    return n != 0 && n <= BUFFER - at
           && sx126x_write_buffer(NULL, at, frame, (uint8_t)n) == SX126X_STATUS_OK;
}

bool sx1262_rest(void) {
    return sx126x_set_standby(NULL, SX126X_STANDBY_CFG_XOSC) == SX126X_STATUS_OK;
}

bool sx1262_send_prepare(uint8_t at, size_t n) {
    enum sx1262_mode mode;
    return may_send && n != 0 && n < LEN_MAX && n <= BUFFER - at
           && sx126x_set_buffer_base_address(NULL, at, 0) == SX126X_STATUS_OK
           && length_set((uint8_t)n)
           && sx126x_set_rf_freq_in_pll_steps(NULL, freq_steps) == SX126X_STATUS_OK && power_set()
           && sx1262_is_tuned() && has_no_error()
           && sx126x_clear_irq_status(NULL, SX126X_IRQ_ALL) == SX126X_STATUS_OK
           && sx1262_mode_get(&mode) && mode == SX1262_RESTS;
}

/* The chip's own time limit, in its steps of 15.625 us: the frame, what is around it, and 2 ms. */
static uint32_t limit_steps(size_t n) {
    const uint32_t us = (uint32_t)(PHY_FRAME_EXTRA_BYTES + n) * PHY_BYTE_US + 2000u;
    return us * 8u / 125u;
}

bool sx1262_send(size_t n) {
    enum sx1262_mode mode;
    const uint32_t   limit = limit_steps(n);
    bool ok = may_send && n != 0 && n < LEN_MAX && guard.freq_new && guard.freq_steps == freq_steps
              && guard.amplifier_told && guard.power_told && guard.power <= sx1262_board_power();
    if (ok) {
        guard.command[0] = SEND;
        guard.command[1] = (uint8_t)(limit >> 16);
        guard.command[2] = (uint8_t)(limit >> 8);
        guard.command[3] = (uint8_t)limit;
        sx1262_board_sends(true);
        guard.open = true;
        ok         = sx126x_set_tx_with_timeout_in_rtc_step(NULL, limit) == SX126X_STATUS_OK;
        guard.open = false;
    }
    ok = ok && sx1262_mode_get(&mode) && mode == SX1262_SENDS;
    if (!ok) {
        sx1262_stop();
    }
    return ok;
}

bool sx1262_receive(void) {
    const bool rests = sx1262_rest();
    sx1262_board_sends(false);
    const bool ok =
        rests && length_set(LEN_MAX)
        && sx126x_clear_irq_status(NULL, SX126X_IRQ_ALL) == SX126X_STATUS_OK
        && sx126x_set_rx_with_timeout_in_rtc_step(NULL, SX126X_RX_CONTINUOUS) == SX126X_STATUS_OK;
    if (!ok) {
        sx1262_stop();
    }
    return ok && sx1262_is_receiving();
}
#endif

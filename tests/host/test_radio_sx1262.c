/* The radio task's part for the SX1262 (radio/radio_sx1262.c) in an image that may send, with the
 * shared receiver, the rules and the real driver on the simulated chip (sx1262_chip.h):
 *   - "send" passes the guard only as the one command it was opened for;
 *   - a device's frame to us is answered within 1 ms, once, and no other frame is;
 *   - nothing is sent on a busy channel, too late, or once another frame has begun;
 *   - whatever goes wrong, the chip does not go on sending, and soon receives again. */
#include "csl.h"
#include "radio_internal.h"

#include "../../radio/sx1262.c"

#define air txrules_air
#include "../../radio/txrules.c"
#undef air

#include "sx1262_chip.h"

/* Both have static functions of these names. */
#define begin radio_begin
#define start radio_start
#define send  radio_send
#include "../../radio/radio_sx1262.c"
#undef begin
#undef start
#undef send

#include "ccm.h"
#include "link.h"
#include "test.h"
#include "zone.h"

#include <stdlib.h>

#define CHANNEL 16u
#define HZ      ((uint32_t)PHY_CARRIER_HZ(CHANNEL))
#define PAN     0x1234u

/* --- The bus, the pins and the clock -------------------------------------------------------------
 */
/* The task stands still once, before the first such command from pause_at on (0: any byte). */
static uint64_t pause_at = NEVER, pause_us;
static uint8_t  pause_op;
/* One wrong bit, or byte: the first command `flip` from flip_us on, but flip_skip. */
static uint8_t  flip, flip_to;
static uint64_t flip_us;
static unsigned flip_skip;
static bool     flipped;
static uint64_t dies_at = NEVER; /* the chip no longer answers */

static bool     antenna; /* is the transmitter's */
static unsigned bad_antenna;
static bool     woken;
static uint32_t edge_us;

static void look(void) {
    /* Where nothing else may be: sending without the antenna, and the other way round. */
    bad_antenna += chip.mode == M_TX && !antenna;
    bad_antenna += chip.mode == M_RX && antenna;
}
uint8_t spi1_xfer(uint8_t o) {
    if (model_now_us >= pause_at && (pause_op == 0 || (chip.n == 0 && o == pause_op))) {
        pause_at = NEVER;
        model_wait(pause_us);
    }
    if (flip != 0 && !flipped && model_now_us >= flip_us && chip.n == 0 && o == flip
        && (flip_skip == 0 || flip_skip-- == 0)) {
        flipped = true;
        o       = flip_to;
    }
    if (model_now_us >= dies_at) {
        dies_at   = NEVER;
        chip.dead = true;
    }
    return model_xfer(o);
}
void spi1_read(uint8_t *d, size_t n) {
    while (n--) {
        *d++ = spi1_xfer(0);
    }
}
void spi1_select(enum spi1_dev d) {
    model_select();
}
void spi1_deselect(enum spi1_dev d) {
    model_deselect();
    if (flip == 0) {
        look();
    }
}
static void model_edge(void) {
    edge_us = (uint32_t)model_now_us;
    woken   = true;
}
void sx1262_board_reset(bool on) {
    antenna = false;
    model_reset(on);
}
bool sx1262_board_is_busy(void) {
    return model_busy();
}
void     sx1262_board_edges_start(void) {}
uint32_t sx1262_board_edge_us(void) {
    return edge_us;
}
bool sx1262_board_dio1_is_high(void) {
    return !chip.reset && (chip.irq & chip.dio1) != 0;
}
void sx1262_board_sends(bool on) {
    antenna = on;
}
int sx1262_board_power(void) {
    return -9;
}
#define GAIN 15
int sx1262_board_gain(void) {
    return GAIN;
}
uint32_t timebase_us(void) {
    model_wait(1);
    return (uint32_t)model_now_us;
}
void delay_us(uint32_t us) {
    model_wait(us);
}
uint64_t now64(void) {
    return model_now_us;
}

/* --- The rest of the radio task
 * ------------------------------------------------------------------- */
TaskHandle_t    radio_self = (TaskHandle_t)&chip;
struct counters radio_minute, radio_total;
uint32_t        pending_bits;
TickType_t      xTaskGetTickCount(void) {
    return (TickType_t)(model_now_us / 1000u);
}
void log_printf(const char *f, ...) {}
void fw_panic(const char *what, const char *file, int line) {
    CHECK(false);
    abort();
}
void radio_extui_log(void) {}
void freqoff_add(struct freqoff *f, int units) {}
void zone_note_text(const struct zone_note *n, char *out, size_t cap) {}

static const uint8_t own[8]    = {0x11, 0x22, 0x33, 0x44, 0x55, 0xC5, 0x1B, 0x00};
static const uint8_t other[8]  = {0xB1, 0xB2, 0xB3, 0xB4, 0xB5, 0xC5, 0x1B, 0x00};
static const uint8_t device[8] = {0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xC5, 0x1B, 0x00};
static bool          with_key  = true;
bool                 link_ready(void) {
    return with_key;
}
const uint8_t *link_own(void) {
    return own;
}
bool link_uplink_room(void) {
    return true;
}
bool csl_may_ack(void) {
    return true;
}
bool link_rx_from_network(enum link_rx r) {
    return true;
}
const struct zone_note *link_zone_note(void) {
    return NULL;
}
static uint8_t      got[MAC_FRAME_MAX + 1u];
static size_t       got_len;
static unsigned     got_n, beacons;
static uint64_t     got_end_us;
static bool         got_own_end;
static enum link_rx says = LINK_RX_FORWARDED;
enum link_rx
link_on_frame(const uint8_t *f, size_t len, bool crc_ok, uint64_t end_64, uint32_t ms) {
    memcpy(got, f, len);
    got_len    = len;
    got_end_us = end_64;
    got_n++;
    return says;
}
void beacon_answer(uint32_t end, bool own_end) {
    got_own_end = own_end;
    beacons++;
}

static void sleep_ms(void) {
    const uint64_t until = model_now_us + 1000u;
    while (!woken && model_now_us < until) {
        const uint64_t next = air_next();
        model_wait(next < until ? (next > model_now_us ? next - model_now_us : 1u)
                                : until - model_now_us);
    }
    woken = false;
}
void tx_wait_tick(void) {
    sleep_ms();
}
static void (*happens)(void);
static void pass(void) {
    if (happens != NULL) {
        happens();
    }
    sleep_ms();
    model_wait(5); /* until the task runs */
    rx_service(0);
    if (!tx_watch()) {
        radio_reinit();
    }
}
static void run_ms(unsigned ms) {
    const uint64_t until = model_now_us + 1000ull * ms;
    while (model_now_us < until) {
        pass();
    }
}

/* --- Runs
 * ------------------------------------------------------------------------------------------ */
static uint8_t        to_us[MAC_FRAME_MAX], to_other[MAC_FRAME_MAX], ack[MAC_ACK_LEN];
static unsigned       data_len;
static uint64_t       ends_us;
static struct ccm_key key;

static unsigned data(uint8_t out[MAC_FRAME_MAX], const uint8_t to[8], unsigned dgram) {
    static const uint8_t dg[MAC_FRAME_MAX];
    const size_t n = mac_build_data(&key, out, MAC_FRAME_MAX, false, 7, to, device, 9, dg, dgram);
    CHECK(n != 0);
    return (unsigned)n;
}

static int loudness = -60;
/* The end of its sync word is in us from now. */
static void send_in(uint32_t us, const uint8_t *f, unsigned len, bool crc_ok) {
    memcpy(air.b, f, len);
    air.len     = (uint8_t)len;
    air.sync_us = model_now_us + us;
    air.end_us  = air.sync_us + (len + 3u) * 160u;
    air.synced  = false;
    air.crc_ok  = crc_ok;
    air.dbm     = loudness;
    air.hz      = HZ;
    ends_us     = air.end_us;
}

static void fresh(void) {
    memset(&chip, 0, sizeof chip);
    memset(&model_out, 0, sizeof model_out);
    memset(&radio_total, 0, sizeof radio_total);
    chip.reset  = true;
    air.sync_us = air.end_us = NEVER;
    air_more                 = NULL;
    fallen_us                = 0;
    pause_at = dies_at = NEVER;
    flip               = 0;
    flipped = model_hangs = false;
    happens               = NULL;
    says                  = LINK_RX_FORWARDED;
    got_n = beacons = bad_antenna = 0;
    acks_failed = acks_cca_busy = acks_cca_late = 0;
    model_now_us += 3700u * 1000000ull; /* the last hour's airtime is over */
    for (unsigned i = 0; i < 61u; i++) {
        (void)txrules_on_air();
        (void)txrules_toff_left_us();
        (void)txrules_airtime_used_us();
    }
    CHECK(radio_configure(CHANNEL));
    model_out.clock_stops = 0;
    run_ms(5);
}

/* It receives, and all is as it was. */
static void receives(void) {
    CHECK_EQ(chip.mode, M_RX);
    CHECK(!chip.reset && !antenna);
    CHECK(is_tuned() || air.hz != HZ);
    CHECK_EQ(chip.misuse, 0);
    CHECK_EQ(bad_antenna, 0);
    CHECK_EQ(model_out.not_tados, 0);
    CHECK_EQ(model_out.strong, 0);
    CHECK(!radio_rx_open() && !radio_on_air());
}
/* So many frames of ours, and all whole. */
static void sent(unsigned n) {
    CHECK_EQ(model_out.n, n);
    CHECK_EQ(model_out.whole, n);
    if (n != 0) {
        CHECK_EQ(model_out.power, 0xF7);
        CHECK_EQ(model_out.freq, sx126x_convert_freq_in_hz_to_pll_step(HZ));
    }
}
static void answered(void) {
    sent(1);
    CHECK_EQ(model_out.len, MAC_ACK_LEN);
    CHECK_MEM(model_out.b, ack, MAC_ACK_LEN);
    CHECK(model_out.begin_us > ends_us && model_out.begin_us - ends_us <= 1000u);
}

/* --- The guard
 * ------------------------------------------------------------------------------------- */
static unsigned commands(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < 256u; i++) {
        n += chip.seen[i];
    }
    return n;
}
static void test_guard(void) {
    static const uint8_t may[]              = {0x80, 0x82, 0x86, 0x8A, 0x8B, 0x8C, 0x8E, 0x8F, 0x95,
                                               0x97, 0x08, 0x0D, 0x89, 0x98, 0x02, 0x07, 0x12, 0x13,
                                               0x14, 0x15, 0x17, 0x1D, 0x1E, 0xC0, 0x0E, 0x93, 0x9D};
    static const uint8_t opened_for[SEND_N] = {SEND, 0x00, 0x12, 0x34};
    uint8_t              c[9]               = {0}, back[2];
    for (unsigned open = 0; open < 2u; open++) {
        for (unsigned op = 0; op < 256u; op++) {
            for (unsigned read = 0; read < 2u; read++) {
                memset(&chip, 0, sizeof chip);
                chip.mode  = M_XOSC;
                guard.open = open != 0;
                memcpy(guard.command, opened_for, SEND_N);
                c[0]          = (uint8_t)op;
                const bool ok = (read ? sx126x_hal_read(NULL, c, 2, back, 2)
                                      : sx126x_hal_write(NULL, c, 9, NULL, 0))
                                == SX126X_HAL_STATUS_OK;
                CHECK_EQ(ok, memchr(may, (int)op, sizeof may) != NULL);
                CHECK_EQ(commands(), ok);
                CHECK_EQ(chip.sent, 0);
            }
        }
    }
    /* The command it was opened for, once, and none that differs from it in a bit. */
    for (unsigned bit = 0; bit <= SEND_N * 8u; bit++) {
        memset(&chip, 0, sizeof chip);
        chip.mode  = M_XOSC;
        guard.open = true;
        memcpy(c, opened_for, SEND_N);
        if (bit < SEND_N * 8u) {
            c[bit / 8u] ^= (uint8_t)(1u << bit % 8u);
        }
        (void)sx126x_hal_write(NULL, c, SEND_N, NULL, 0);
        CHECK_EQ(chip.sent, bit == SEND_N * 8u);
        (void)sx126x_hal_write(NULL, opened_for, SEND_N, NULL, 0);
        CHECK_EQ(chip.sent, bit == SEND_N * 8u || c[0] != SEND);
        guard.open       = false;
        chip.mode        = M_XOSC;
        const unsigned n = chip.sent;
        (void)sx126x_hal_write(NULL, opened_for, SEND_N, NULL, 0);
        CHECK(sx126x_set_tx_cw(NULL) != SX126X_STATUS_OK);
        CHECK(sx126x_set_tx_infinite_preamble(NULL) != SX126X_STATUS_OK);
        CHECK_EQ(chip.sent, n);
    }
    /* Not opened unless the chip was told all that it takes, and set up for it. */
    for (unsigned lacks = 0; lacks < 8u; lacks++) {
        fresh();
        CHECK(sx1262_load(LOAD_AT, to_us, 20) && sx1262_rest() && sx1262_send_prepare(LOAD_AT, 20));
        size_t n = 20;
        switch (lacks) {
            case 0:
                guard.freq_new = false;
                break;
            case 1:
                guard.freq_steps++;
                break;
            case 2:
                guard.power = -8;
                break;
            case 3:
                guard.power_told = false;
                break;
            case 4:
                guard.amplifier_told = false;
                break;
            case 5:
                may_send = false;
                break;
            case 6:
                n = 0;
                break;
            default:
                n = 128;
        }
        CHECK(!sx1262_send(n));
        sent(0);
        CHECK(chip.reset && !antenna);
    }
    /* Each frame needs the frequency again. */
    fresh();
    CHECK(sx1262_load(LOAD_AT, to_us, 20) && sx1262_rest() && sx1262_send_prepare(LOAD_AT, 20));
    CHECK(sx1262_send(20));
    model_wait(20000);
    CHECK(!guard.freq_new && !guard.power_told && !guard.amplifier_told); /* told each time */
    CHECK(!sx1262_send(20));
    CHECK_EQ(model_out.n, 1);
    /* Set up as the listener has it, it cannot send at all. */
    CHECK(sx1262_start(HZ, false));
    CHECK(!chip.dio2_switches);
    CHECK(!sx1262_send_prepare(LOAD_AT, 20) && !sx1262_send(20));
    CHECK_EQ(model_out.n, 1);
}

/* --- Answers
 * ---------------------------------------------------------------------------------------- */
static void test_answers(void) {
    /* Of every length, wherever in the buffer it is. */
    for (unsigned first = 0; first < 256u; first += 51u) {
        model_rx_start = (uint8_t)first;
        for (unsigned dg = 1; dg <= MAC_DATA_MAX_DGRAM; dg += first == 0 ? 1u : 9u) {
            fresh();
            data_len = data(to_us, own, dg);
            CHECK(mac_ack_for_data(ack, to_us, own, 0));
            send_in(2000, to_us, data_len, true);
            run_ms(60);
            answered();
            receives();
            CHECK_EQ(got_n, 1);
            CHECK_EQ(got_len, data_len);
            CHECK_MEM(got, to_us, data_len);
            CHECK_EQ(got_end_us, ends_us);
            CHECK_EQ(radio_total.ack_sent, 1);
            CHECK_EQ(radio_total.tx_fail + radio_total.reinit + acks_failed + acks_cca_busy, 0);
            CHECK_EQ(model_out.clock_stops, 0);
            CHECK_EQ(model_out.end_us - model_out.begin_us, (MAC_ACK_LEN + 11u) * 160u);
            CHECK(txrules_airtime_used_us() >= (MAC_ACK_LEN + 11u) * 160u + 40u);
        }
    }
    model_rx_start = 200;
    data_len       = data(to_us, own, 40);
    CHECK(mac_ack_for_data(ack, to_us, own, 0));
    CHECK_EQ(data(to_other, other, 40), data_len);

    /* The chip is late with its word, and the device's signal reads as there for a while. */
    unsigned answers = 0;
    for (unsigned late = 0; late <= 400u; late += 50u) {
        for (unsigned fall = 0; fall <= 600u; fall += 50u) {
            fresh();
            late_end_us = late;
            fall_us     = fall;
            send_in(2000, to_us, data_len, true);
            run_ms(40);
            receives();
            CHECK_EQ(got_n, 1);
            /* As it allows for 0.1 ms of the first. */
            CHECK(model_out.n == 0 || model_out.begin_us - ends_us <= 900u + late);
            CHECK_EQ(model_out.n + acks_cca_busy, 1);
            answers += model_out.n;
            CHECK(model_out.n == 1 || fall > late + 250u);
        }
    }
    CHECK(answers > 60u);
    late_end_us = fall_us = 0;

    /* Another device's, a damaged one, one that is no Data frame, and with no key. */
    for (unsigned i = 0; i < 4u; i++) {
        uint8_t wake[MAC_WAKE_LEN];
        mac_build_wakeup(wake, PAN, 4, device, 3);
        fresh();
        with_key = i != 3u;
        if (i == 2u) {
            send_in(2000, wake, sizeof wake, true);
        } else {
            send_in(2000, i == 0 ? to_other : to_us, data_len, i != 1u);
        }
        run_ms(40);
        with_key = true;
        sent(0);
        receives();
        CHECK_EQ(got_n, 1);
    }

    /* Two seconds of dialogue: each of its frames is answered, and one of another between them not.
     */
    fresh();
    for (unsigned i = 0; i < 20u; i++) {
        send_in(2000, i % 4u == 3u ? to_other : to_us, data_len, true);
        run_ms(100);
        receives();
    }
    CHECK_EQ(got_n, 20);
    sent(15);
}

/* Another frame begins at each moment around the answer: it is answered only before that. */
static uint32_t       second_after;
static const uint8_t *second;
static void           second_comes(void) {
    if (second != NULL) {
        const uint8_t *f = second;
        const uint64_t e = ends_us;
        second           = NULL;
        send_in(second_after, f, data_len, true);
        ends_us = e;
    }
}
static void test_second_frame(void) {
    unsigned both = 0, none = 0;
    for (unsigned after = 1; after < 1100u; after += 7u) {
        fresh();
        second_after = after;
        second       = to_other;
        air_more     = second_comes;
        send_in(2000, to_us, data_len, true);
        run_ms(60);
        receives();
        CHECK(model_out.n <= 1u);
        CHECK(got_n >= 1u);
        if (model_out.n == 1u) {
            answered();
            /* Only if it had listened to the end by then; that one is lost. */
            CHECK(model_out.asked_us <= ends_us + after + ANSWER_STEPS_US);
            CHECK_EQ(got_n, 1);
            both++;
        } else {
            none++;
            /* Begun while it listened: heard as well. */
            CHECK(got_n == 2u || after > 200u);
        }
        CHECK_EQ(radio_total.reinit, 0);
    }
    CHECK(both > 50u && none > 30u);
    /* The same with one too faint to make the channel busy, so that only its sync word tells. */
    for (unsigned after = 1; after < 700u; after++) {
        fresh();
        second_after = after;
        second       = to_other;
        air_more     = second_comes;
        send_in(2000, to_us, data_len, true);
        model_wait(3000);
        loudness = -95;
        run_ms(60);
        loudness = -60;
        receives();
        CHECK(model_out.n == 0 || model_out.asked_us <= ends_us + after + ANSWER_STEPS_US);
        CHECK(model_out.n == 1u || got_n == 2u || after > 200u);
        CHECK_EQ(radio_total.reinit, 0);
    }
    /* The second one is to us and the first is not. */
    fresh();
    second_after = 3000;
    second       = to_us;
    air_more     = second_comes;
    send_in(2000, to_other, data_len, true);
    run_ms(60);
    sent(1);
    CHECK_EQ(got_n, 2);
    receives();
}

/* Something else on the channel, from each moment after the frame on. */
static int  noise_dbm;
static void noise(void) { /* as the signal of a frame that is over */
    air.dbm = noise_dbm;
}
static void test_busy(void) {
    /* A signal that does not go away. The board adds 15 dB: -88 at the antenna reads as -73. */
    for (int dbm = -95; dbm <= -40; dbm++) {
        fresh();
        fall_us = 3000000;
        send_in(2000, to_us, data_len, true);
        run_ms(5);
        noise_dbm = dbm;
        noise();
        run_ms(60);
        receives();
        sent(dbm < -73);
        CHECK_EQ(acks_cca_busy, dbm >= -73);
        CHECK(chip.seen[0x15] < 100u); /* it did not listen on and on */
        /* A frame of the task: the last look before it. */
        const unsigned before = model_out.n;
        run_ms(200);
        uint8_t wake[MAC_WAKE_LEN];
        mac_build_wakeup(wake, PAN, 4, device, 3);
        const enum radio_tx_result r = radio_tx_start_cca(wake, sizeof wake, 0);
        CHECK_EQ(r, dbm < -73 ? RADIO_TX_OK : RADIO_TX_CCA);
        if (r == RADIO_TX_OK) {
            CHECK(radio_tx_finish(true));
        }
        CHECK_EQ(model_out.n, before + (r == RADIO_TX_OK));
        receives();
        fall_us = 0;
    }
}

/* The task stands still for a while, wherever it is: late, it does not answer. */
static void test_late(void) {
    static const uint8_t ops[] = {0,
                                  0x12,
                                  0x02,
                                  0x13,
                                  0x14,
                                  0x15,
                                  0x1D,
                                  0x1E,
                                  0x0E,
                                  0x80,
                                  0x8F,
                                  0x8C,
                                  0x86,
                                  0x17,
                                  0xC0,
                                  0x83,
                                  0x82};
    unsigned             done = 0, not_done = 0;
    for (unsigned o = 0; o < sizeof ops; o++) {
        for (unsigned us = 50; us < 9000u; us += us < 1000u ? 50u : 1000u) {
            fresh();
            pause_op              = ops[o];
            pause_at              = model_now_us + 2000u + (data_len + 3u) * 160u;
            pause_us              = us;
            const unsigned rested = chip.seen[0x80];
            send_in(2000, to_us, data_len, true);
            run_ms(60);
            receives();
            CHECK_EQ(got_n, 1);
            CHECK(model_out.n <= 1u);
            CHECK_EQ(radio_total.reinit, 0);
            /* Late before it has listened, it does not even stop receiving. */
            CHECK(us <= 700u || o == 0 || o > 8u || chip.seen[0x80] == rested);
            /* Nothing can be asked after the last look, so what stands still there is late. */
            if (model_out.n == 1u && ops[o] != 0x83u) {
                CHECK(model_out.begin_us - ends_us <= 1000u);
            }
            done += model_out.n;
            not_done += model_out.n == 0;
            /* And the next one is answered as ever. */
            const unsigned n = model_out.n;
            run_ms(200);
            model_out.n = model_out.whole = 0;
            send_in(2000, to_us, data_len, true);
            run_ms(60);
            CHECK_EQ(got_n, 2);
            answered();
            (void)n;
        }
    }
    CHECK(done > 50u && not_done > 50u);
    /* It did not hear the channel for a while in the middle of its listening. */
    for (unsigned us = 20; us <= 200u; us += 60u) {
        fresh();
        pause_op = 0x15;
        pause_at = model_now_us + 2000u + (data_len + 3u) * 160u + 180u;
        pause_us = us;
        send_in(2000, to_us, data_len, true);
        run_ms(60);
        sent(us <= 80u);
        receives();
    }
    /* Both frames before it looked, the second too faint to make the channel busy. */
    fresh();
    pause_op     = 0x12;
    pause_at     = model_now_us + 2000u + (data_len + 3u) * 160u;
    pause_us     = 300;
    second_after = 150;
    second       = to_other;
    air_more     = second_comes;
    send_in(2000, to_us, data_len, true);
    model_wait(3000);
    loudness = -95;
    run_ms(60);
    loudness = -60;
    sent(0);
    CHECK_EQ(got_n, 2);
    receives();
}

/* --- Frames of the task
 * ------------------------------------------------------------------------------ */
static void test_task_frames(void) {
    uint8_t f[MAC_FRAME_MAX], wake[MAC_WAKE_LEN];
    mac_build_wakeup(wake, PAN, 4, device, 3);
    fresh();
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_BUSY);
    CHECK(radio_tx_finish(true));
    CHECK_EQ(model_out.len, MAC_WAKE_LEN);
    CHECK_MEM(model_out.b, wake, sizeof wake);
    sent(1);
    receives();

    /* A train with its frame: the gaps are well under Tdisregard, and the device's answer to it,
     * 0.35 ms after its end, is heard. */
    fresh();
    uint64_t end = 0;
    for (unsigned i = 0; i < 100u; i++) {
        CHECK_EQ((i == 0 ? radio_tx_start_cca : radio_tx_start)(wake, sizeof wake, 0), RADIO_TX_OK);
        CHECK(radio_tx_finish(true));
        CHECK(i == 0 || model_out.begin_us - end < 1000u);
        end = model_out.end_us;
    }
    static const uint8_t dg[MAC_FRAME_MAX];
    const size_t         n = mac_build_data(&key, f, sizeof f, false, 8, device, own, 1, dg, 60);
    CHECK_EQ(radio_tx_start(f, n, 0), RADIO_TX_OK);
    end = model_out.asked_us + TX_START_US + (n + 11u) * 160u;
    uint8_t theirs[MAC_ACK_LEN];
    CHECK(mac_ack_for_data(theirs, f, device, 0));
    memcpy(air.b, theirs, sizeof theirs);
    air.len     = sizeof theirs;
    air.sync_us = end + 350u + 8u * 160u;
    air.end_us  = air.sync_us + (sizeof theirs + 3u) * 160u;
    air.synced  = false;
    air.crc_ok  = true;
    air.dbm     = -60;
    air.hz      = HZ;
    CHECK(radio_tx_finish(true));
    CHECK_EQ(chip.mode, M_RX);
    CHECK(model_now_us < end + 350u);
    CHECK_MEM(model_out.b, f, n);
    run_ms(30);
    sent(101);
    CHECK_EQ(got_n, 1);
    CHECK_MEM(got, theirs, sizeof theirs);
    CHECK_EQ(model_out.clock_stops, 0);
    receives();
    /* Within its pause nothing goes but what the rules let. */
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_TOFF);
    run_ms(100);

    /* What the rules refuse leaves the chip as it is: a wrong network, no answer named. */
    const unsigned seen = chip.seen[0x80];
    mac_build_wakeup(wake, PAN + 1u, 4, device, 3);
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_REFUSED);
    CHECK_EQ(radio_tx_answer(wake, sizeof wake, NULL, TXGATE_PAIRING), RADIO_TX_REFUSED);
    txrules_set_net(CHANNEL + 1u, PAN);
    mac_build_wakeup(wake, PAN, 4, device, 3);
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_REFUSED);
    txrules_set_net(CHANNEL, PAN);
    CHECK_EQ(chip.seen[0x80], seen);
    sent(101);
    /* A frame that is arriving is not run over by one that was to listen first. */
    send_in(500, to_us, data_len, true);
    model_wait(1000);
    CHECK_EQ(radio_tx_start_cca(wake, sizeof wake, 0), RADIO_TX_CCA);
    run_ms(40);
    CHECK_EQ(got_n, 2);
    /* Nor one too faint to make the channel busy, whenever it begins. */
    fresh();
    loudness = -95;
    send_in(500, to_us, data_len, true);
    loudness = -60;
    model_wait(1000);
    CHECK_EQ(radio_tx_start_cca(wake, sizeof wake, 0), RADIO_TX_CCA);
    rx_service(0); /* it has seen its start */
    CHECK_EQ(radio_tx_start_cca(wake, sizeof wake, 0), RADIO_TX_CCA);
    run_ms(40);
    CHECK_EQ(got_n, 1);
    for (unsigned us = 1; us < 250u; us++) {
        fresh();
        loudness = -95;
        send_in(us, to_other, data_len, true);
        loudness                          = -60;
        const uint64_t             begins = air.sync_us;
        const enum radio_tx_result r      = radio_tx_start_cca(wake, sizeof wake, 0);
        CHECK(r == RADIO_TX_CCA || (r == RADIO_TX_OK && model_out.asked_us <= begins + 85u));
        if (r == RADIO_TX_OK) {
            CHECK(radio_tx_finish(true));
        }
        run_ms(40);
        CHECK_EQ(got_n, r != RADIO_TX_OK);
    }

    /* Counted before it goes. */
    fresh();
    const uint32_t used = txrules_airtime_used_us();
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
    CHECK(txrules_airtime_used_us() - used >= (MAC_WAKE_LEN + 11u) * 160u);
    CHECK(radio_tx_finish(true));

    /* The calibration is too old, or the frequency is not as told. */
    fresh();
    radio_cal_expire();
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_NO_LOCK);
    radio_recalibrate();
    CHECK(radio_cal_ok());
    CHECK_EQ(cal_good_at, cal_at);
    chip.reg[0x88D] ^= 1u;
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_REFUSED);
    run_ms(100);
    sent(0);
    receives();
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
    CHECK(radio_tx_finish(true));
    sent(1);
}

/* A request for a beacon goes on with its end, and the beacon can go. */
static void test_beacon(void) {
    fresh();
    says = LINK_RX_BEACON_ANSWER;
    send_in(2000, to_other, 20, true);
    run_ms(20);
    CHECK_EQ(beacons, 1);
    CHECK(got_own_end);
    CHECK_EQ(got_end_us, ends_us);
}

/* The chip's own limit ends what does not end by itself. */
static void test_hangs(void) {
    uint8_t wake[MAC_WAKE_LEN];
    mac_build_wakeup(wake, PAN, 4, device, 3);
    fresh();
    model_hangs = true;
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
    CHECK(!radio_tx_finish(true));
    CHECK(chip.tx_longest <= (MAC_WAKE_LEN + 11u) * 160u + 2000u);
    CHECK_EQ(chip.mode, M_RX);
    CHECK_EQ(radio_total.tx_fail, 1);
    run_ms(200);
    send_in(2000, to_us, data_len, true);
    run_ms(60);
    CHECK_EQ(model_out.n, 2);
    CHECK_EQ(model_out.whole, 0);
    CHECK(chip.tx_longest <= (MAC_ACK_LEN + 11u) * 160u + 2000u);
    CHECK_EQ(acks_failed, 1);
    /* Nor does the task wait for ever if the chip says nothing at all. */
    model_hangs = true;
    run_ms(200);
    model_out.n = 0;
    send_in(2000, to_us, data_len, true);
    while (model_out.n == 0) {
        pass();
    }
    chip.tx_limit_us = 0;
    run_ms(20);
    CHECK_EQ(chip.mode, M_RX);
    CHECK_EQ(acks_failed, 2);
    run_ms(200);
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
    chip.tx_limit_us  = 0;
    const uint64_t at = model_now_us;
    CHECK(!radio_tx_finish(true));
    CHECK(model_now_us - at < 40000u);
    CHECK_EQ(chip.mode, M_RX);
    model_hangs = false;
    receives();
    run_ms(200);
    send_in(2000, to_us, data_len, true);
    run_ms(60);
    CHECK_EQ(model_out.whole, 1);
}

/* --- What can go wrong
 * --------------------------------------------------------------------------------- */
/* A command that comes to the chip as another. */
static void test_turned(void) {
    uint8_t wake[MAC_WAKE_LEN];
    mac_build_wakeup(wake, PAN, 4, device, 3);
    /* "Receive" in place of "send", which leaves the antenna with a transmitter that is off. */
    fresh();
    flip = 0x83, flip_to = 0x82, flip_us = 0, flip_skip = 0;
    CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_SPI);
    CHECK(flipped && chip.reset && !antenna);
    /* The other way round, with nothing to be sent. */
    fresh();
    flip = 0x82, flip_to = 0x83, flip_us = 0, flip_skip = 0;
    CHECK(!sx1262_receive());
    CHECK(flipped && chip.reset && !antenna);
    CHECK(chip.tx_longest < 200u);
    /* The frequency does not arrive at a new set-up. It has read back before, so that fails. */
    fresh();
    flip = 0x86, flip_to = 0x87, flip_us = 0, flip_skip = 0;
    CHECK(!sx1262_start(HZ, true));
    CHECK(flipped && chip.reset);
    flip = 0;
}

static void one_of_each(void) { /* an answer, then a frame of the task */
    uint8_t wake[MAC_WAKE_LEN];
    mac_build_wakeup(wake, PAN, 4, device, 3);
    send_in(2000, to_us, data_len, true);
    run_ms(150);
    const enum radio_tx_result r = radio_tx_start_cca(wake, sizeof wake, 0);
    if (r == RADIO_TX_OK || r == RADIO_TX_SPI || r == RADIO_TX_STATE) {
        (void)radio_tx_finish(r == RADIO_TX_OK);
    }
    if (!tx_watch()) {
        radio_reinit();
    }
}
/* It no longer answers from some moment on: nothing is sent then, and it is held in reset. */
static void test_dies(void) {
    unsigned answers = 0;
    for (unsigned at = 0; at < 1200u; at += 3u) {
        fresh();
        dies_at = model_now_us + 2000u + (data_len + 3u) * 160u + at;
        send_in(2000, to_us, data_len, true);
        run_ms(60);
        CHECK(chip.dead && chip.reset && !antenna);
        CHECK(model_out.n <= 1u);
        answers += model_out.n;
        CHECK(!radio_rx_open());
        const unsigned n = model_out.n;
        uint8_t        wake[MAC_WAKE_LEN];
        mac_build_wakeup(wake, PAN, 4, device, 3);
        CHECK(radio_tx_start(wake, sizeof wake, 0) != RADIO_TX_OK);
        CHECK_EQ(model_out.n, n);
        chip.dead   = false;
        chip.misuse = 0; /* it may have died under a command */
        health_check();
        run_ms(200);
        receives();
        model_out.n = model_out.whole = 0;
        send_in(2000, to_us, data_len, true);
        run_ms(60);
        answered();
    }
    CHECK(answers > 100u);
}

/* One wrong bit in any command, and "send" in place of any but the question that would show it. It
 * never sends for longer than the frame that it was to send may take, and soon it receives. */
static unsigned tried;
static void     wrong_bit(uint8_t from, uint8_t to) {
    for (unsigned skip = 0; skip < 60u; skip++) {
        fresh();
        flip      = from;
        flip_to   = to;
        flip_us   = model_now_us;
        flip_skip = skip;
        one_of_each();
        if (!flipped) {
            break;
        }
        flip = 0;
        tried++;
        CHECK(chip.tx_longest <= (MAC_ACK_LEN + 11u) * 160u + 2145u);
        health_check();
        run_ms(11);
        CHECK_EQ(chip.mode, M_RX);
        CHECK(!antenna);
        const unsigned n = model_out.n;
        run_ms(200);
        CHECK_EQ(model_out.n, n); /* and nothing by itself */
        /* The next frame has the right power, whatever the chip took for one. */
        flip             = 0;
        model_out.strong = 0;
        uint8_t wake[MAC_WAKE_LEN];
        mac_build_wakeup(wake, PAN, 4, device, 3);
        CHECK_EQ(radio_tx_start(wake, sizeof wake, 0), RADIO_TX_OK);
        CHECK(radio_tx_finish(true));
        CHECK_EQ(model_out.strong, 0);
    }
    flip = 0;
}
static void test_wrong_bit(void) {
    static const uint8_t used[] = {0x80,
                                   0x82,
                                   0x86,
                                   0x8C,
                                   0x8F,
                                   0x02,
                                   0x12,
                                   0x13,
                                   0x14,
                                   0x15,
                                   0x17,
                                   0x1D,
                                   0x1E,
                                   0x0E,
                                   0x83,
                                   0xC0,
                                   0x8E,
                                   0x95};
    for (unsigned i = 0; i < sizeof used; i++) {
        for (unsigned bit = 0; bit < 8u; bit++) {
            wrong_bit(used[i], (uint8_t)(used[i] ^ 1u << bit));
        }
        if (used[i] != 0xC0 && used[i] != 0x83) {
            wrong_bit(used[i], 0x83);
        }
    }
    CHECK(tried > 500u);
}

/* It loses its set-up, stops or sends by itself. */
static void test_recovers(void) {
    /* While our answer should be on the air it receives. */
    fresh();
    send_in(2000, to_us, data_len, true);
    while (model_out.n == 0) {
        pass();
    }
    CHECK_EQ(radio_total.reinit, 0);
    mode_set(M_RX);
    pass();
    CHECK_EQ(radio_total.reinit, 1);
    for (unsigned i = 0; i < 6u; i++) {
        fresh();
        switch (i) {
            case 0:
                chip.reset = true;
                model_reset(false);
                break;
            case 1:
                chip.reg[0x6C1] ^= 1u;
                break;
            case 2:
                chip.errors = 0x40;
                break;
            case 3:
                mode_set(M_XOSC);
                break;
            case 4:
                mode_set(M_SLEEP);
                break;
            default:
                antenna = false;
                mode_set(M_TX);
        }
        pass();
        CHECK(chip.mode != M_TX);
        health_check();
        run_ms(50);
        CHECK_EQ(radio_total.reinit, 1);
        CHECK_EQ(chip.mode, M_RX);
        CHECK(is_tuned() || air.hz != HZ);
        model_out.n = model_out.whole = 0;
        send_in(2000, to_us, data_len, true);
        run_ms(60);
        answered();
    }
}

int main(void) {
    static const uint8_t zeros[16];
    ccm_set_key(&key, zeros);
    txrules_set_identity(own);
    txrules_set_net(CHANNEL, PAN);
    data_len = data(to_us, own, 40);
    CHECK(mac_ack_for_data(ack, to_us, own, 0));
    CHECK_EQ(data(to_other, other, 40), data_len);
    test_guard();
    test_answers();
    test_second_frame();
    test_busy();
    test_late();
    test_task_frames();
    test_beacon();
    test_hangs();
    test_turned();
    test_dies();
    test_recovers();
    test_wrong_bit();
    return TEST_REPORT("test_radio_sx1262");
}

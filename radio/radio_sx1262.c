/* The SX1262's part of the radio task (radio/radio_chip.h), over its driver radio/sx1262.c. Only in
 * an image that may send (docs/boards/esp32s3/sx1262-sending.md); one that only listens has the
 * listener alone. Nothing here has run on a real chip.
 *
 * The chip hands over whole frames, so the task itself answers a device, right after its frame, and
 * no interrupt sends. The interrupt only wakes the task; what happened is asked of the chip, and
 * its pin DIO1 stays high until then. */
#include "radio_internal.h"

#include "airtime.h"
#include "cca.h"
#include "log.h"
#include "phy.h"
#include "sx1262.h"
#include "timebase.h"

#if !RADIO_TX_ALLOWED
#error "an image that only listens has the listener alone"
#endif

#define AIR_US     25000u /* no frame takes longer */
#define LOAD_AT    128u   /* a frame of the task goes into the upper half of the chip's buffer */
#define TAKE_MAX   4u     /* events in one pass */
#define HEAD_BYTES MAC_HDR_LEN

_Static_assert(LOAD_AT + MAC_FRAME_MAX <= 256u, "it does not go round");

static uint8_t  channel;
static uint32_t channel_hz;

static struct {
    bool     begun; /* a frame is on its way, since begun_us */
    uint32_t begun_us;
    uint32_t last_edge_us;
    uint32_t marks;
    bool     answers; /* our Enhanced ACK is on the air, or over and not yet noticed */
    bool     away;    /* it was to answer, and no longer receives */
    bool     broken;  /* stopped: it has to be set up again */
} rx;

static bool is_up(void) {
    return gdo_irq_on && !rx.broken;
}
/* Nothing more is asked of the chip until tx_watch() has it set up again, at the end of the pass.
 */
static void fail(void) {
    sx1262_stop();
    txrules_over();
    rx.broken = true;
}

/* --- Interrupts ----------------------------------------------------------------------------- */
/* No storm guard: DIO1 rises only after the task has made the chip forget what was there. */
volatile bool     gdo_irq_on;
volatile uint32_t acks_failed, acks_cca_busy, acks_cca_late;

void gdo_irq_setup(void) {
    sx1262_board_edges_start();
}
void radio_rx_storm(void) {}

/* --- Bring-up, calibration, health ------------------------------------------------------------ */
uint64_t        cal_at, cal_good_at;
static bool     cal_ok;
static uint32_t cal_us;
static bool     verified; /* the frequency, for one frame or answer */
static uint32_t verified_us;

/* A start sets everything up again and calibrates. */
static bool start(void) {
    radio_ack_cancel();
    txrules_over();
    rx.begun = rx.answers = rx.away = rx.broken = verified = false;
    rx.marks++;
    gdo_irq_on = sx1262_start(channel_hz, true);
    cal_at     = now64();
    cal_ok     = gdo_irq_on;
    if (cal_ok) {
        cal_good_at = cal_at;
        cal_us      = timebase_us();
    }
    return gdo_irq_on;
}

static void frequency_log(void) {
    uint32_t set, back;
    if (sx1262_frequency_get(&set, &back)) {
        LOG("radio: frequency set to %08lx, reads back %08lx: %s",
            (unsigned long)set,
            (unsigned long)back,
            set == back ? "compared before each frame" : "it cannot be checked");
    }
}

bool radio_configure(uint8_t ch) {
    if (ch > PHY_MAX_CHANNEL) {
        fw_panic("radio: no channel of the plan", __FILE__, __LINE__);
    }
    channel    = ch;
    channel_hz = (uint32_t)PHY_CARRIER_HZ(ch);
    if (!start()) {
        LOG("radio: the SX1262 does not answer or is not well");
        return false;
    }
    frequency_log();
    LOG("radio: RX on channel %u (%lu Hz), MAY SEND, with %d dBm at the chip",
        (unsigned)channel,
        (unsigned long)channel_hz,
        sx1262_board_power());
    return true;
}

void radio_reinit(void) {
    COUNT(reinit);
    const bool ok = start();
    LOG("radio: set up again%s", ok ? "" : ", and it does not work");
}

/* Most of its settings cannot be read back, so they are all made again with it. Deaf for 20 ms. */
void radio_recalibrate(void) {
    if (!start()) {
        LOG("radio: periodic set-up failed; trying again");
        radio_reinit();
    }
}

void health_check(void) {
    if (!gdo_irq_on || !sx1262_is_well()) {
        LOG("radio: health: %s", gdo_irq_on ? "it lost its settings" : "it does not work");
        radio_reinit();
    }
}

bool tx_watch(void) {
    enum sx1262_mode mode;
    if (!gdo_irq_on) {
        return true; /* held in reset */
    }
    if (!rx.broken) {
        const bool known = sx1262_mode_get(&mode);
        if (known
            && (rx.answers ? mode == SX1262_SENDS || mode == SX1262_RESTS
                           : mode == SX1262_RECEIVES)) {
            return true;
        }
        LOG("radio: %s",
            !known                 ? "no answer"
            : mode == SX1262_SENDS ? "SENDS, not ours"
                                   : "stopped");
    }
    fail();
    return false;
}

/* --- Receive ---------------------------------------------------------------------------------- */
static bool is_begun(void) {
    return rx.begun && (uint32_t)(timebase_us() - rx.begun_us) < AIR_US;
}
bool radio_rx_open(void) {
    return rx.answers || is_begun() || sx1262_board_dio1_is_high();
}
bool radio_on_air(void) {
    return is_begun() || (!rx.answers && sx1262_board_dio1_is_high());
}
bool packet_arriving(void) {
    return radio_rx_open();
}
/* Something that the chip has to say may be a start or an end, so then no two are the same. */
uint32_t radio_rx_mark(void) {
    if (sx1262_board_dio1_is_high()) {
        rx.marks++;
    }
    return rx.marks;
}
/* The frame at mark has ended here, and none has begun since. */
bool radio_rx_same(uint32_t mark) {
    return radio_rx_mark() == mark;
}

/* Less what the board surely adds, so that all limits are those at the antenna. */
static int at_antenna_x2(int16_t dbm) {
    return 2 * ((int)dbm - sx1262_board_gain());
}
bool radio_rssi_x2(int *x2) {
    int16_t dbm = 0;
    if (!is_up() || rx.answers || !sx1262_signal_get(&dbm)) {
        *x2 = 0;
        return false;
    }
    *x2 = at_antenna_x2(dbm);
    return true;
}

bool rx_flush_and_arm(void) {
    radio_ack_cancel();
    rx.begun = rx.answers = rx.away = false;
    rx.marks++;
    if (is_up() && !sx1262_receive()) {
        fail();
    }
    return is_up();
}

/* --- The answer ------------------------------------------------------------------------------- */
/* Times from the moment at which the board knew that the frame had ended, about 0.1 ms after its
 * end [I]. The answer has to begin within 1 ms of that end (docs/radio.md, "ACK timing"), and
 * begins 0.15 ms after "send". */
#define ANSWER_FADE_US   400u /* until here the device's own signal may still read as there */
#define ANSWER_LISTEN_US 240u
#define ANSWER_LATEST_US 750u /* "send" */
#define ANSWER_STEPS_US  60u  /* from the listen's end to "send" */
_Static_assert(ANSWER_LISTEN_US >= CCA_MIN_US + 60u, "a CCA interval, and some");
/* From radio_ack_prepare() to the answer's end, at most. */
#define ANSWER_TAIL_US (1000u + AIRTIME_FRAME_US(MAC_ACK_LEN))

bool radio_cal_ok(void) {
    return cal_ok && (uint32_t)(timebase_us() - cal_us) <= RADIO_CAL_MAX_AGE_US;
}
void radio_cal_expire(void) {
    cal_ok = false;
}

bool radio_tx_verify(void) {
    verified    = is_up() && sx1262_is_tuned();
    verified_us = timebase_us();
    if (!verified && is_up()) {
        fail();
    }
    return verified;
}

enum radio_tx_result radio_ack_prepare(const uint8_t ack[MAC_ACK_LEN],
                                       const uint8_t answered[MAC_HDR_LEN]) {
    tx_ack.prepared = false;
    if (!radio_cal_ok()) {
        return RADIO_TX_NO_LOCK;
    }
    const enum radio_tx_result r = txrules_ack(
        verified ? channel : TXGATE_NO_CHANNEL, ack, answered, ANSWER_TAIL_US, verified_us);
    verified = false;
    return r;
}
void radio_ack_cancel(void) {
    tx_ack.prepared = false;
}

/* "Send". Stamped once more when it has begun, as then its end is not taken for earlier than it
 * is: the chip needs 0.15 ms to begin. */
static bool send(size_t n) {
    txrules_starts(n);
    if (!sx1262_send(n)) {
        fail();
        return false;
    }
    txrules_starts(n);
    return true;
}

/* The channel is quiet: from the first reading without the device's own signal on, each one. */
static bool answer_listens(uint32_t end_us, uint32_t mark) {
    struct cca c;
    bool       faded = false;
    for (;;) {
        int            x2  = 0;
        const bool     ok  = radio_rssi_x2(&x2);
        const uint32_t now = timebase_us();
        if (!ok || !radio_rx_same(mark)) {
            return false;
        }
        if (!faded) {
            faded = x2 < 2 * PSA_CCA_BUSY_DBM;
            if (!faded && (uint32_t)(now - end_us) > ANSWER_FADE_US) {
                return false;
            }
            cca_begin(&c, now, PSA_CCA_BUSY_DBM);
        }
        if (faded) {
            cca_sample(&c, now, ok, x2);
            if ((uint32_t)(now - c.begin_us) >= ANSWER_LISTEN_US) {
                return cca_verdict(&c, now) == CCA_CLEAR;
            }
        }
    }
}

/* Sends the Enhanced ACK that radio_ack_consider() has prepared for this frame, or not at all. */
static bool answer(const struct sx1262_frame *f, uint32_t end_us, uint32_t mark) {
    if (!tx_ack.prepared) {
        return false;
    }
    tx_ack.prepared = false;
    /* Into the buffer before the frame, where the next one comes last. */
    const uint8_t at = (uint8_t)((f->at >= MAC_ACK_LEN ? f->at : 256u) - MAC_ACK_LEN);
    if (!sx1262_load(at, tx_ack.buf + 1, MAC_ACK_LEN)) {
        fail();
        return false;
    }
    if (!answer_listens(end_us, mark)) {
        acks_cca_busy++;
        return false;
    }
    if ((uint32_t)(timebase_us() - end_us) > ANSWER_LATEST_US - ANSWER_STEPS_US) {
        acks_cca_busy++;
        acks_cca_late++;
        return false;
    }
    if (!sx1262_rest()) {
        fail();
        return false;
    }
    rx.away = true;
    /* A frame that began meanwhile is another's, and is lost, as the chip no longer receives. */
    const bool same = radio_rx_same(mark);
    if (!same || !sx1262_send_prepare(at, MAC_ACK_LEN)
        || (uint32_t)(timebase_us() - end_us) > ANSWER_LATEST_US) {
        acks_failed++;
        acks_cca_late += same;
        return false;
    }
    if (!send(MAC_ACK_LEN)) {
        acks_failed++;
        return false;
    }
    rx.answers = true;
    return true;
}

/* Our answer is over, or should be: receive again. */
static void answer_service(void) {
    uint16_t events = 0;
    if (!rx.answers) {
        return;
    }
    const bool told = sx1262_board_dio1_is_high();
    if (!told && txrules_on_air()) {
        return;
    }
    if (told && !sx1262_events_take(&events)) {
        fail();
    }
    if (!(events & SX1262_SENT)) {
        COUNT(tx_fail);
        acks_failed++;
    }
    txrules_over();
    (void)rx_flush_and_arm();
}

/* DIO1 is high: a frame began, or is in. */
static void take(void) {
    static uint8_t      b[MAC_FRAME_MAX + 1u];
    struct sx1262_frame f;
    uint16_t            events;
    const uint32_t      edge = sx1262_board_edge_us();
    const bool          own  = edge != rx.last_edge_us;
    rx.last_edge_us          = edge;
    rx.marks++;
    if (!sx1262_events_take(&events)) {
        fail();
        return;
    }
    if (events & SX1262_SYNC) {
        /* With SX1262_FRAME it is that one's start or the next one's: taken for the next one's. */
        rx.begun    = true;
        rx.begun_us = own ? edge : timebase_us();
    }
    if (!(events & SX1262_FRAME)) {
        return;
    }
    const bool     alone  = !(events & SX1262_SYNC);
    const bool     timed  = alone && own;
    const uint32_t end_us = timed ? edge : timebase_us();
    const uint32_t mark   = rx.marks;
    if (alone) {
        rx.begun = false;
    }
    if (!sx1262_frame_get(&f)) {
        fail();
        return;
    }
    if (f.len == 0 || f.len > sizeof b) {
        COUNT(bad_len);
        return;
    }
    const unsigned head     = f.len < HEAD_BYTES ? f.len : HEAD_BYTES;
    bool           ok       = sx1262_frame_read(&f, 0, b, head);
    bool           answered = false;
    if (ok && timed && f.crc_ok && head == HEAD_BYTES) {
        radio_ack_consider(b, mark, true);
        answered = answer(&f, end_us, mark);
    }
    /* The rest before it receives again, which starts at the front of the buffer. A newer frame
     * that is in too: which one was read is not certain, and its device sends again. */
    uint16_t newer = 0;
    ok             = ok && is_up() && sx1262_frame_read(&f, head, b + head, f.len - head)
         && (answered || sx1262_events_get(&newer));
    if (!ok) {
        COUNT(spi_err);
        fail();
        return;
    }
    if (rx.away && !answered) {
        (void)rx_flush_and_arm();
    }
    if (newer & SX1262_FRAME) {
        COUNT(stale);
        return;
    }
    radio_frame(&(struct radio_frame){.mac     = b,
                                      .len     = f.len,
                                      .crc_ok  = f.crc_ok,
                                      .rssi_x2 = at_antenna_x2(f.dbm),
                                      .fe      = RADIO_FE_NONE,
                                      .end_us  = end_us,
                                      .own_end = timed,
                                      .acked   = answered});
}

void rx_service(uint32_t bits) {
    (void)bits; /* DIO1 says it, whoever has taken the notification */
    answer_service();
    for (unsigned i = 0; i < TAKE_MAX && is_up() && !rx.answers && sx1262_board_dio1_is_high();
         i++) {
        take();
    }
    if (rx.begun && !is_begun()) {
        rx.begun = false; /* the chip dropped it: too long, or no frame at all */
    }
    wake_service();
}

/* --- Send ---------------------------------------------------------------------------------------
 */
static enum radio_tx_result
begin(const uint8_t *frame, size_t len, const uint8_t *answered, unsigned flags, bool cca) {
    radio_ack_cancel();
    if (txrules_on_air()) {
        return RADIO_TX_BUSY;
    }
    if (!radio_cal_ok() || !is_up()) {
        return RADIO_TX_NO_LOCK;
    }
    struct txrules_pass        pass;
    const enum radio_tx_result r = txrules_frame(
        radio_tx_verify() ? channel : TXGATE_NO_CHANNEL, frame, len, answered, flags, &pass);
    verified = false;
    if (r != RADIO_TX_OK) {
        return r;
    }
    const uint32_t mark = radio_rx_mark();
    if (cca && radio_on_air()) {
        return RADIO_TX_CCA;
    }
    if (!sx1262_load(LOAD_AT, frame, len)) {
        fail();
        return RADIO_TX_SPI;
    }
    if (cca) {
        int x2 = 0;
        if (!radio_rssi_x2(&x2) || x2 >= 2 * PSA_CCA_BUSY_DBM || !radio_rx_same(mark)) {
            return RADIO_TX_CCA;
        }
    }
    if (!txrules_charge(len, &pass)) {
        return RADIO_TX_DUTY;
    }
    rx.begun = rx.answers = false;
    rx.marks++;
    if (!sx1262_rest() || !sx1262_send_prepare(LOAD_AT, len) || !send(len)) {
        fail();
        return RADIO_TX_SPI;
    }
    txrules_sent(frame, len, &pass);
    return RADIO_TX_OK;
}

enum radio_tx_result radio_tx_start(const uint8_t *frame, size_t len, unsigned flags) {
    return begin(frame, len, NULL, flags, false);
}
enum radio_tx_result radio_tx_start_cca(const uint8_t *frame, size_t len, unsigned flags) {
    return begin(frame, len, NULL, flags, true);
}
#if RADIO_PSA && RADIO_FP_COALESCE
enum radio_tx_result radio_tx_followup(const uint8_t *frame, size_t len, unsigned flags) {
    return begin(frame, len, NULL, flags | TXRULES_FOLLOWUP, true);
}
#endif
enum radio_tx_result radio_tx_answer(const uint8_t *frame,
                                     size_t         len,
                                     const uint8_t  answered[MAC_HDR_LEN],
                                     unsigned       flags) {
    if (answered == NULL) {
        txrules_refuse(TXGATE_NO_ANSWER);
        return RADIO_TX_REFUSED;
    }
    return begin(frame, len, answered, flags, false);
}

bool radio_tx_finish(bool started) {
    uint16_t events = 0;
    while (started && !sx1262_board_dio1_is_high() && txrules_on_air()) {
        tx_wait_tick();
    }
    if (started && sx1262_board_dio1_is_high() && !sx1262_events_take(&events)) {
        fail();
    }
    const bool ok = (events & SX1262_SENT) != 0;
    if (!ok) {
        COUNT(tx_fail);
    }
    txrules_over();
    return rx_flush_and_arm() && ok;
}

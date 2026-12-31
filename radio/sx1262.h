/* The SX1262 radio of the ESP boards (docs/boards/esp32s3/sx1262.md), set up for tado's radio
 * format. Semtech's driver (vendor/sx126x_driver) makes the chip's commands, and every one of them
 * passes sx126x_hal_write() or sx126x_hal_read() in sx1262.c, which sends only those it knows.
 *
 * An image with RADIO_TX_ALLOWED 0 only receives: it has no function that sends, and those two
 * refuse every command that starts a transmission. In one with 1 they let "send" through for
 * sx1262_send() alone (sx1262.c, "Transmit guard"; docs/boards/esp32s3/sx1262-sending.md). One task
 * uses it. Nothing here has run on a real chip. */
#ifndef SX1262_H
#define SX1262_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Resets the chip, sets it up and receives on `hz`. False if it does not answer or is not well: it
 * is then held in reset, where it can do nothing, until the next start. Takes about 20 ms. sends:
 * it may send afterwards, always false in an image that only listens. */
bool sx1262_start(uint32_t hz, bool sends);
void sx1262_stop(void); /* holds it in reset */

/* To be asked after every use of the chip: one wrong bit on the wires makes "send" of "receive".
 * If it does anything but receive, or does not say, its reset pin stops it at once. */
bool sx1262_is_receiving(void);

/* What can be read of its settings is as it was set, and it reports no error. */
bool sx1262_is_well(void);

enum sx1262_mode { SX1262_RECEIVES, SX1262_SENDS, SX1262_RESTS, SX1262_ELSE };
bool sx1262_mode_get(enum sx1262_mode *mode);

/* What happened. The chip forgets what is taken, which lets DIO1 go low. */
#define SX1262_SYNC    0x0008u /* a frame begins: its sync word is in */
#define SX1262_FRAME   0x0002u /* a frame is in, whole */
#define SX1262_SENT    0x0001u /* a frame of ours is out */
#define SX1262_TIMEOUT 0x0200u /* one of ours was cut off by the chip's own time limit */
bool sx1262_events_get(uint16_t *events);
bool sx1262_events_take(uint16_t *events);

/* The last frame that came in. The chip goes on receiving behind it, so its bytes stay until the
 * next frame has come in as well. */
struct sx1262_frame {
    uint8_t len; /* 0..255, as the frame says itself */
    uint8_t at;  /* its place in the chip's buffer */
    bool    crc_ok;
    int16_t dbm; /* the signal, on average */
};
bool sx1262_frame_get(struct sx1262_frame *out);
bool sx1262_frame_read(const struct sx1262_frame *f, unsigned from, uint8_t *out, size_t n);

bool sx1262_signal_get(int16_t *dbm); /* on the channel now */

/* The frequency as the chip was told, and as registers that no datasheet names give it back, both
 * in its own steps. Whether they do is to be found out (docs/boards/esp32s3/sx1262.md, "The
 * transmit guard"). */
bool sx1262_frequency_get(uint32_t *set, uint32_t *back);
/* If they did at the start, they still do. */
bool sx1262_is_tuned(void);

/* --- Sending: only in an image with RADIO_TX_ALLOWED 1 --------------------------------------- */
/* In this order. radio_sx1262.c calls them, after the rules of txrules.h have let the frame
 * through.
 *   load: n bytes into the chip's buffer, while it still receives, up to its end at most;
 *   rest: it stops receiving, and its clock runs on;
 *   send_prepare: the frame's place and length, the frequency once more, and that it is well;
 *   send: the antenna and "send". False: it does not send, and is held in reset.
 * The frame is over with SX1262_SENT, or SX1262_TIMEOUT, or when receive() cuts it off. */
bool sx1262_load(uint8_t at, const uint8_t *frame, size_t n);
bool sx1262_rest(void);
bool sx1262_send_prepare(uint8_t at, size_t n);
bool sx1262_send(size_t n);
/* Receives again. False: it does not, and is held in reset. */
bool sx1262_receive(void);

/* --- What the board has for it, beside the bus of spi1.h ----------------------------------- */
void sx1262_board_reset(bool on);
bool sx1262_board_is_busy(void); /* the pin BUSY */
/* From now on the calling task is notified, with bit 0, when DIO1 rises. */
void     sx1262_board_edges_start(void);
uint32_t sx1262_board_edge_us(void); /* when it last did, by timebase_us() */
bool     sx1262_board_dio1_is_high(void);
/* The antenna is the transmitter's, just before "send", or the receiver's. A reset takes it from
 * the transmitter as well. */
void sx1262_board_sends(bool on);
int  sx1262_board_power(void); /* what the chip is told to send with, dBm, -9 at least */
int  sx1262_board_gain(void);  /* what the board surely adds to a signal before the chip, dB */

#endif

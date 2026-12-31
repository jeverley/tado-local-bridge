#ifndef BOARD_SYSTEM_H
#define BOARD_SYSTEM_H

/* What the machine offers, whatever runs on it: each board provides these, and
 * the framework and the protocols may both call them. What has to do with the
 * home is in board_interface.h, for the framework alone. Two things are missing
 * here on purpose, as the framework has a safe way to each: a restart
 * (bridge_restart()) and the flash (bridge_records.h, and "Keep" in bridge.h).
 * An image provides those that its parts use. */

#include <stddef.h>
#include <stdint.h>

/* A line for the log, without its line end. Either task. It never holds a
 * serial, a key or the home's number. */
void board_log_write(const char *line);

/* Of cryptographic quality. */
void board_random_get(uint8_t *out, size_t n);

/* Milliseconds since the start. It wraps after 49 days, so compare two of them
 * by their difference. Any task. */
uint32_t board_ms_get(void);

/* Why the board last started. */
enum board_start {
    BOARD_START_UNKNOWN,
    BOARD_START_POWER,
    BOARD_START_BROWNOUT, /* the supply dropped for a moment */
    BOARD_START_WATCHDOG,
    BOARD_START_SOFTWARE,
};
enum board_start board_start_reason_get(void);

/* Memory for a buffer that is needed only now and then: n bytes, not cleared,
 * or NULL if the bridge needs what is left for itself. */
void *board_memory_borrow(size_t n);
void  board_memory_give_back(void *p);

/* Between the two tasks, around copies of a few microseconds. Never nested. */
void board_lock(void);
void board_unlock(void);

/* Any task: give the protocol its turn (protocol_poll()) soon, as work for it
 * was queued. Does nothing before the first turn. */
void board_wake(void);

/* Only with no server. */
void board_sha256_get(const uint8_t *p, size_t n, uint8_t out[32]);

#endif

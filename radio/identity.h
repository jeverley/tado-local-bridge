#ifndef IDENTITY_H
#define IDENTITY_H

#include "store.h"

#include <stdbool.h>

/* The bridge's identity (#21): serial and EUI-64, from a version 2 or 3
 * record also the Ethernet MAC (#39), and from a version 3 record the
 * auth/token credential (#59, protocols/server/session.c), from the identity record in external
 * flash (radio/store.h, docs/boards/ib01/design.md "Persistent storage"), read once at
 * boot by the radio task (it owns SPI1) and then fixed.
 *
 * A board that has none can make one up when its owner asks (identity_make()).
 *
 * Fail closed: without a valid record the bridge has no identity. The
 * radio link then has no own address, so nothing is acknowledged, answered
 * or sent and no network record is read (radio/radio_network.c); the session does
 * not authenticate to the server (protocols/server/session.c); the power LED shows
 * fault code 4 (docs/boards/ib01/hardware.md "LED roles"). */

enum identity_state {
    IDENTITY_PENDING, /* the radio task has not read the record yet */
    IDENTITY_NONE,    /* no valid record (or the flash was not usable): no identity */
    IDENTITY_OK,
};

/* Radio task, or on the ESP32-S3 the bridge's task where that one does not run,
 * once, after flash_boot(): reads the record if flash_ok, then
 * publishes the result to the other tasks. */
void identity_boot(bool flash_ok);

/* Any task. Once it is not IDENTITY_PENDING it never changes again. The
 * net task waits for it before it sets the Ethernet MAC (boards/ib01/net.c). */
enum identity_state identity_state(void);

/* There is no trace of an identity record, so identity_make() can write one. */
bool identity_is_blank(void);
/* Makes up a serial and an EUI-64 and stores them, marked as generated: the
 * next start uses them. Only while identity_is_blank(), so it never replaces
 * one, and only where the board's store_port_ functions write there: the
 * IB01's refuse. The one task that may write the radio's records then. */
bool identity_make(void);

/* The identity, or NULL unless identity_state() is IDENTITY_OK. */
const struct store_id *identity(void);

#endif

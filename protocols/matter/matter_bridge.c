/* Matter on the bridge (docs/matter.md): its turns, which the board gives every local
 * protocol, and what the stack needs besides the network (matter_lwip.c). Its apps
 * and the setup code are on the config page alone (mt_page.c). */
#include "matter_lwip.h"
#include "matter_port.h"

#include "board_system.h"
#include "bridge.h"
#include "bridge_protocol.h"
#include "bridge_records.h"

#include <stdio.h>

static bool begun, more;

void protocol_start(void) {}

bool protocol_poll(uint32_t now_ms, bool has_address) {
    if (bridge_kvs_reset_is_pending()) {
        bridge_kvs_reset_apply(now_ms);
    }
    if (bridge_kvs_reset_is_applied()) {
        return false; /* the apps are being forgotten, and the restart follows */
    }
    if (!begun) {
        if (!has_address) {
            return false;
        }
        begun = true;
        matter_init(now_ms);
        if (!matter_lwip_init()) {
            board_log_write("matter: no room for its ports");
        }
    }
    matter_lwip_poll();
    more = matter_poll(now_ms);
    return false; /* not at once, see below */
}

/* After a long step the loop waits for one tick, so that a task of lower priority
 * can feed the watchdog. */
uint32_t protocol_next_ms(uint32_t now_ms) {
    return !begun || bridge_kvs_reset_is_applied() ? UINT32_MAX : more ? 1u : matter_next_ms(now_ms);
}

void protocol_address_changed(void) {
    if (begun) {
        matter_address_changed();
    }
}

void protocol_reset_request(bool everything) {
    static const uint8_t drop[] = {BRIDGE_KVS_DOMAIN_FRAMEWORK};
    bridge_kvs_reset_request(drop, everything ? sizeof drop : 0u);
}

void matter_port_random(void *out, size_t n) {
    board_random_get(out, n);
}

void matter_port_log(const char *what, uint32_t value) {
    char line[96];
    (void)snprintf(line, sizeof line, "matter: %s %lu", what, (unsigned long)value);
    board_log_write(line);
}

enum matter_boot matter_port_boot(void) {
    switch (board_start_reason_get()) {
        case BOARD_START_POWER:
            return MATTER_BOOT_POWER;
        case BOARD_START_BROWNOUT:
            return MATTER_BOOT_BROWNOUT;
        case BOARD_START_WATCHDOG:
            return MATTER_BOOT_WATCHDOG;
        case BOARD_START_SOFTWARE:
            return MATTER_BOOT_SOFTWARE;
        default:
            return MATTER_BOOT_UNKNOWN;
    }
}

/* The framework's records, three for each app and one more. */
_Static_assert(MATTER_RECORDS *MATTER_APPS < BRIDGE_RECORDS_MAX, "a place for each");
_Static_assert(MATTER_RECORD_MAX <= BRIDGE_RECORD_MAX, "and room in it");
static unsigned place(unsigned app, enum matter_record what) {
    return MATTER_RECORDS * app + (unsigned)what;
}

static enum matter_io answer(enum bridge_io io) {
    return io == BRIDGE_IO_DONE   ? MATTER_IO_DONE
           : io == BRIDGE_IO_BUSY ? MATTER_IO_BUSY
                                  : MATTER_IO_FAILED;
}

enum matter_io
matter_port_read(unsigned app, enum matter_record what, void *out, size_t max, size_t *n) {
    return answer(bridge_record_read(place(app, what), out, max, n));
}

enum matter_io matter_port_write(unsigned                  app,
                                 enum matter_record        what,
                                 const struct matter_part *parts,
                                 unsigned                  n) {
    _Static_assert(MATTER_PARTS_MAX <= BRIDGE_RECORD_PARTS_MAX, "parts");
    struct bridge_part p[BRIDGE_RECORD_PARTS_MAX] = {{NULL, 0}};
    if (n == 0u) {
        return answer(bridge_record_remove(place(app, what)));
    }
    for (unsigned i = 0; i < n && i < BRIDGE_RECORD_PARTS_MAX; i++) {
        p[i] = (struct bridge_part){parts[i].p, parts[i].n};
    }
    return answer(bridge_record_write(place(app, what), p, n));
}

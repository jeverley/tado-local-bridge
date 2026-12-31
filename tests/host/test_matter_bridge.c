/* Matter's link to the framework (protocols/matter/matter_bridge.c): its turns, its
 * records and why the board started, with a made-up stack, framework and board. */
#include "test.h"

#include "matter_lwip.h"
#include "matter_port.h"

#include "board_system.h"
#include "bridge.h"
#include "bridge_protocol.h"
#include "bridge_records.h"

#include <string.h>

/* --- The stack and its network ------------------------------------------------ */
static unsigned inits, polls, changes;
static uint32_t polled_at;
static bool     more_to_do, no_room;

void matter_init(uint32_t now_ms) {
    (void)now_ms;
    inits++;
}
bool matter_poll(uint32_t now_ms) {
    polls++;
    polled_at = now_ms;
    return more_to_do;
}
uint32_t matter_next_ms(uint32_t now_ms) {
    return now_ms + 7u;
}
void matter_address_changed(void) {
    changes++;
}
bool matter_lwip_init(void) {
    return !no_room;
}
void matter_lwip_poll(void) {}

/* --- The framework ------------------------------------------------------------ */
static bool    pending, applied;
static uint8_t dropped[4];
static size_t  drops;

void bridge_kvs_reset_request(const uint8_t *drop, size_t n) {
    memcpy(dropped, drop, n);
    drops   = n;
    pending = true;
}
bool bridge_kvs_reset_is_pending(void) {
    return pending;
}
void bridge_kvs_reset_apply(uint32_t now_ms) {
    (void)now_ms;
    pending = false;
    applied = true;
}
bool bridge_kvs_reset_is_applied(void) {
    return applied;
}

static enum bridge_io io;
static unsigned       asked, removed;
static size_t         written;

enum bridge_io bridge_record_read(unsigned id, void *out, size_t max, size_t *n) {
    (void)out;
    asked = id;
    *n    = max;
    return io;
}
enum bridge_io bridge_record_write(unsigned id, const struct bridge_part *parts, unsigned count) {
    asked   = id;
    written = 0;
    for (unsigned i = 0; i < count; i++) {
        written += parts[i].n;
    }
    return io;
}
enum bridge_io bridge_record_remove(unsigned id) {
    asked = id;
    removed++;
    return io;
}

/* --- The board ---------------------------------------------------------------- */
static enum board_start why;
static char             logged[128];

enum board_start board_start_reason_get(void) {
    return why;
}
void board_random_get(uint8_t *out, size_t n) {
    memset(out, 0x5a, n);
}
void board_log_write(const char *line) {
    snprintf(logged, sizeof logged, "%s", line);
}

/* --- Tests -------------------------------------------------------------------- */
static void test_turns(void) {
    protocol_start();
    CHECK(!protocol_poll(1000, false));
    protocol_address_changed();
    CHECK(inits == 0u && polls == 0u && changes == 0u);
    CHECK_EQ(protocol_next_ms(1000), UINT32_MAX);

    no_room = true;
    CHECK(!protocol_poll(1001, true));
    CHECK(inits == 1u && polls == 1u && polled_at == 1001u);
    CHECK(strcmp(logged, "matter: no room for its ports") == 0);
    CHECK_EQ(protocol_next_ms(1001), 1008u);
    protocol_address_changed();
    CHECK_EQ(changes, 1u);

    /* Also with no address any more. After a long step it waits for one tick. */
    more_to_do = true;
    CHECK(!protocol_poll(1002, false));
    CHECK(inits == 1u && polls == 2u);
    CHECK_EQ(protocol_next_ms(1002), 1u);
}

static void test_records(void) {
    uint8_t out[8];
    size_t  n = sizeof out;
    io        = BRIDGE_IO_DONE;
    CHECK_EQ(matter_port_read(0, MATTER_RECORD_APP, out, sizeof out, &n), MATTER_IO_DONE);
    CHECK_EQ(asked, 0u);
    CHECK_EQ(matter_port_read(2, MATTER_RECORD_CREDS, out, sizeof out, &n), MATTER_IO_DONE);
    CHECK_EQ(asked, 8u);
    const struct matter_part p[3] = {{"ab", 2}, {"cde", 3}, {"f", 1}};
    io                            = BRIDGE_IO_BUSY;
    CHECK_EQ(matter_port_write(1, MATTER_RECORD_ROOT, p, 3), MATTER_IO_BUSY);
    CHECK(asked == 4u && written == 6u && removed == 0u);
    io = BRIDGE_IO_FAILED;
    CHECK_EQ(matter_port_write(MATTER_APPS, MATTER_RECORD_APP, NULL, 0), MATTER_IO_FAILED);
    CHECK(asked == 15u && removed == 1u);
}

static void test_board(void) {
    static const enum matter_boot is[] = {
        [BOARD_START_UNKNOWN]  = MATTER_BOOT_UNKNOWN,
        [BOARD_START_POWER]    = MATTER_BOOT_POWER,
        [BOARD_START_BROWNOUT] = MATTER_BOOT_BROWNOUT,
        [BOARD_START_WATCHDOG] = MATTER_BOOT_WATCHDOG,
        [BOARD_START_SOFTWARE] = MATTER_BOOT_SOFTWARE,
    };
    for (unsigned i = 0; i < sizeof is / sizeof is[0]; i++) {
        why = (enum board_start)i;
        CHECK_EQ(matter_port_boot(), is[i]);
    }
    uint8_t r[2] = {0};
    matter_port_random(r, 1);
    CHECK(r[0] == 0x5au && r[1] == 0u);
    matter_port_log("an app joined", 4000000000u);
    CHECK(strcmp(logged, "matter: an app joined 4000000000") == 0);
}

/* The last one, as nothing runs after it. */
static void test_reset(void) {
    protocol_reset_request(false);
    CHECK_EQ(drops, 0u);
    protocol_reset_request(true);
    CHECK(drops == 1u && dropped[0] == BRIDGE_KVS_DOMAIN_FRAMEWORK);
    unsigned before = polls;
    CHECK(!protocol_poll(2000, true));
    CHECK(applied && polls == before);
    CHECK_EQ(protocol_next_ms(2000), UINT32_MAX);
}

int main(void) {
    test_turns();
    test_records();
    test_board();
    test_reset();
    return TEST_REPORT("test_matter_bridge");
}

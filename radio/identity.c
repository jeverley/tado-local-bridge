/* Bridge identity (#21, #39, #59). See identity.h. */
#include "identity.h"

#include "log.h"
#include "rng.h"

#include "mbedtls/platform_util.h"

#include <string.h>

static struct store_id id;
/* Written by identity_boot()'s task after `id` (release), read by any task
 * (acquire), so a reader that sees IDENTITY_OK sees all of `id`. */
static enum identity_state state = IDENTITY_PENDING;
static bool                blank; /* written before `state`, then by identity_make()'s task */

static void blank_look(void) {
    bool any = true;
    blank    = store_id_probe(&any) && !any;
}

void identity_boot(bool flash_ok) {
    enum identity_state s       = IDENTITY_NONE;
    uint32_t            seq     = 0;
    uint16_t            version = 0;
    if (!flash_ok) {
        LOG("identity: flash not usable: no identity: no radio link, no server session");
    } else if (store_id_load(&id, &seq, &version)) {
        s = IDENTITY_OK;
        /* The serial, as the session logs it; the EUI-64 and the MAC are not
         * logged (no device address in the log, as in radio/radio_rx.c), the
         * credential (#59) never. */
        LOG("identity: record seq %lu, version %u%s: serial %s, EUI-64 set, %s, %s",
            (unsigned long)seq,
            (unsigned)version,
            id.is_generated ? " (generated)" : "",
            id.serial,
            id.has_mac ? "Ethernet MAC set"
                       : "no Ethernet MAC (placeholder MAC, boards/ib01/net.c)",
            id.has_cred ? "auth/token credential set" : "no auth/token credential");
    } else {
        memset(&id, 0, sizeof id);
        blank_look();
        LOG("identity: %s: no radio link, no server session (IB01: provision it with "
            "tools/identity/provision.sh; power LED code 4)",
            blank ? "no identity record" : "no valid identity record, though there is one");
    }
    __atomic_store_n(&state, s, __ATOMIC_RELEASE);
}

enum identity_state identity_state(void) {
    return __atomic_load_n(&state, __ATOMIC_ACQUIRE);
}

const struct store_id *identity(void) {
    return identity_state() == IDENTITY_OK ? &id : NULL;
}

bool identity_is_blank(void) {
    return identity_state() == IDENTITY_NONE && blank;
}

/* Digits that are all as likely: a byte from 250 on is drawn again. */
static bool digits_draw(char *out, unsigned n) {
    for (unsigned got = 0, tries = 0; got < n; tries++) {
        uint8_t b;
        if (tries == 1000u || !rng_try_bytes(&b, 1)) {
            return false;
        }
        if (b < 250u) {
            out[got++] = (char)('0' + b % 10u);
        }
    }
    return true;
}

/* As tado's: "IB" and ten digits, and an EUI-64 that starts 00 1b c5. */
bool identity_make(void) {
    struct store_id made = {.serial = "IB", .eui64 = {0x00, 0x1B, 0xC5}, .is_generated = true};
    if (!identity_is_blank() || !digits_draw(made.serial + 2, 10u)
        || !rng_try_bytes(made.eui64 + 3, sizeof made.eui64 - 3u)) {
        return false;
    }
    const bool ok = store_id_write(&made, NULL);
    blank_look();
    LOG("identity: a generated one %s", ok ? "is stored, for the next start" : "was NOT stored");
    mbedtls_platform_zeroize(&made, sizeof made);
    return ok;
}

/* Records in external flash: the slotted record format, which the boot
 * state also uses (#24, boards/ib01/fwimg.c; this file is linked into the
 * bootloader), the identity record (#21, #39), the network record and the
 * counter log (#37), the device list record (#61), and the factory reset.
 * See store.h and docs/boards/ib01/design.md "Persistent storage (#27)". */
#include "store.h"

#include "crc32.h"
#include "le.h"
#include "mac.h"
#include "store_layout.h"
#include "store_record.h"
#include "txgate.h"

#include "mbedtls/platform_util.h"

#include <string.h>

_Static_assert(STORE_XFER_MAX <= STORE_PAGE && STORE_PAGE % STORE_XFER_MAX == 0,
               "a chunk never crosses a page");
_Static_assert(STORE_REC_HDR + STORE_REC_PAYLOAD + 4u <= STORE_SECTOR, "record fits a slot");
_Static_assert(STORE_SECTOR == STORE_CTR_ENTRIES * STORE_CTR_ENTRY, "log entries fill a sector");
_Static_assert(STORE_CTR_LOW < STORE_CTR_AHEAD, "extend before the reservation runs out");

uint32_t store_crc32(const uint8_t *p, size_t n) {
    return crc32_ieee(p, n);
}

bool store_program_verified(uint32_t addr, const uint8_t *src, size_t n) {
    uint8_t back[STORE_XFER_MAX];
    while (n) {
        size_t room = STORE_PAGE - addr % STORE_PAGE;
        size_t k    = n < STORE_XFER_MAX ? n : STORE_XFER_MAX;
        k           = k < room ? k : room;
        bool ok     = store_port_program(addr, src, k) && store_port_read(addr, back, k)
                  && memcmp(back, src, k) == 0;
        mbedtls_platform_zeroize(back, sizeof back);
        if (!ok) {
            return false;
        }
        addr += (uint32_t)k;
        src += k;
        n -= k;
    }
    return true;
}

bool store_erase_verified(uint32_t sector) {
    if (!store_port_erase(sector)) {
        return false;
    }
    uint8_t buf[STORE_XFER_MAX];
    for (uint32_t off = 0; off < STORE_SECTOR; off += sizeof buf) {
        if (!store_port_read(sector + off, buf, sizeof buf)) {
            return false;
        }
        for (unsigned i = 0; i < sizeof buf; i++) {
            if (buf[i] != 0xFF) {
                return false;
            }
        }
    }
    return true;
}

/* --- Slotted records ------------------------------------------------------- */
static uint8_t rec[STORE_REC_HDR + STORE_REC_PAYLOAD + 4u];

/* One slot: true if it holds a valid record of this kind; payload copied. */
static bool slot_read(uint32_t  addr,
                      uint32_t  magic,
                      uint16_t  version,
                      uint8_t  *payload,
                      uint16_t  len,
                      uint32_t *seq) {
    uint8_t m[4];
    if (!store_port_read(addr, m, sizeof m) || le_get32(m) != magic) {
        return false; /* not ours: read nothing more */
    }
    size_t total = STORE_REC_HDR + len + 4u;
    bool   ok    = store_port_read(addr, rec, total) && le_get32(rec) == magic
              && le_get16(rec + 4) == version && le_get16(rec + 6) == len
              && le_get32(rec + STORE_REC_HDR + len) == store_crc32(rec, STORE_REC_HDR + len);
    if (ok) {
        *seq = le_get32(rec + 8);
        memcpy(payload, rec + STORE_REC_HDR, len);
    }
    mbedtls_platform_zeroize(rec, sizeof rec);
    return ok;
}

bool store_slot_load(uint32_t  slot_a,
                     uint32_t  magic,
                     uint16_t  version,
                     uint8_t  *payload,
                     uint16_t  len,
                     uint32_t *seq) {
    if (len > STORE_REC_PAYLOAD) {
        return false;
    }
    uint8_t  pb[STORE_REC_PAYLOAD];
    uint32_t sa = 0, sb = 0;
    bool     va = slot_read(slot_a, magic, version, payload, len, &sa);
    bool     vb = slot_read(slot_a + STORE_SECTOR, magic, version, pb, len, &sb);
    if (vb && (!va || sb > sa)) {
        memcpy(payload, pb, len);
        sa = sb;
    }
    mbedtls_platform_zeroize(pb, sizeof pb);
    if (va || vb) {
        *seq = sa;
    }
    return va || vb;
}

bool store_slot_pick(uint32_t  slot_a,
                     bool      va,
                     uint32_t  sa,
                     bool      vb,
                     uint32_t  sb,
                     uint32_t *target,
                     uint32_t *newest) {
    *target = (!va || (vb && sa < sb)) ? slot_a : slot_a + STORE_SECTOR;
    *newest = va && vb ? (sa > sb ? sa : sb) : va ? sa : vb ? sb : 0;
    return *newest != 0xFFFFFFFEu;
}

/* Write the record (magic, version, payload, seq newest + 1) into the
 * sector target and read it back. *written: its seq, if not NULL. */
static bool slot_commit(uint32_t       target,
                        uint32_t       magic,
                        uint16_t       version,
                        const uint8_t *payload,
                        uint16_t       len,
                        uint32_t       newest,
                        uint32_t      *written) {
    size_t total = STORE_REC_HDR + len + 4u;
    le_put32(rec, magic);
    le_put16(rec + 4, version);
    le_put16(rec + 6, len);
    le_put32(rec + 8, newest + 1u);
    memcpy(rec + STORE_REC_HDR, payload, len);
    le_put32(rec + STORE_REC_HDR + len, store_crc32(rec, STORE_REC_HDR + len));

    /* Write new, verify, then mark: the magic goes in last. */
    bool ok = store_erase_verified(target)
              && store_program_verified(target + 4u, rec + 4, total - 4u)
              && store_program_verified(target, rec, 4u);
    mbedtls_platform_zeroize(rec, sizeof rec);
    if (!ok) {
        return false;
    }
    /* The whole record once more, as a boot would read it. */
    uint8_t  scratch[STORE_REC_PAYLOAD];
    uint32_t seq = 0;
    ok           = slot_read(target, magic, version, scratch, len, &seq) && seq == newest + 1u
         && memcmp(scratch, payload, len) == 0;
    mbedtls_platform_zeroize(scratch, sizeof scratch);
    if (ok && written) {
        *written = seq;
    }
    return ok;
}

bool store_slot_write(uint32_t       slot_a,
                      uint32_t       magic,
                      uint16_t       version,
                      const uint8_t *payload,
                      uint16_t       len,
                      uint32_t      *written) {
    if (len > STORE_REC_PAYLOAD || magic == 0xFFFFFFFFu) {
        return false;
    }
    uint32_t sa = 0, sb = 0, target, newest;
    bool     va, vb;
    {
        /* Its own scope: slot_commit()'s read-back buffer can take its place. */
        uint8_t scratch[STORE_REC_PAYLOAD];
        va = slot_read(slot_a, magic, version, scratch, len, &sa);
        vb = slot_read(slot_a + STORE_SECTOR, magic, version, scratch, len, &sb);
        mbedtls_platform_zeroize(scratch, sizeof scratch);
    }
    return store_slot_pick(slot_a, va, sa, vb, sb, &target, &newest)
           && slot_commit(target, magic, version, payload, len, newest, written);
}

/* --- Identity record (#21, #39, #59) ---------------------------------------- */
#define ID_MAC_OFF  (STORE_ID_SERIAL_MAX + 8u)
#define ID_CRED_OFF (ID_MAC_OFF + 6u)
_Static_assert(STORE_ID_LEN_V1 == STORE_ID_SERIAL_MAX + 8u, "identity payload layout, v1");
_Static_assert(STORE_ID_LEN_V2 == STORE_ID_LEN_V1 + 6u && ID_MAC_OFF == STORE_ID_LEN_V1,
               "identity payload layout, v2: the v1 payload, then the MAC");
_Static_assert(STORE_ID_LEN_V3 == STORE_ID_LEN_V2 + STORE_ID_CRED_LEN
                   && ID_CRED_OFF == STORE_ID_LEN_V2,
               "identity payload layout, v3: the v2 payload, then the credential");
_Static_assert(STORE_ID_LEN_MAX <= STORE_REC_PAYLOAD, "identity payload fits");
_Static_assert(sizeof(((struct store_id *)0)->eui64) == 8u, "EUI-64");
_Static_assert(sizeof(((struct store_id *)0)->mac) == 6u, "Ethernet MAC");
_Static_assert(sizeof(((struct store_id *)0)->cred) == STORE_ID_CRED_LEN, "credential");

static bool upper(char c) {
    return c >= 'A' && c <= 'Z';
}

bool store_all_are(const uint8_t *p, size_t n, uint8_t v) {
    uint8_t diff = 0;
    for (size_t i = 0; i < n; i++) {
        diff |= (uint8_t)(p[i] ^ v);
    }
    return diff == 0;
}

static bool mac_zero(const uint8_t m[6]) {
    return store_all_are(m, 6u, 0x00);
}

bool store_id_valid(const struct store_id *id) {
    size_t n = 0;
    while (n <= STORE_ID_SERIAL_MAX && id->serial[n] != '\0') {
        char c = id->serial[n];
        if (!(upper(c) || (n >= 2u && c >= '0' && c <= '9'))) {
            return false;
        }
        n++;
    }
    /* A MAC only with has_mac, and then a unicast one (IEEE 802.3: the
     * I/G bit, bit 0 of the first octet, clear), never all zero. */
    bool mac_ok =
        id->has_mac ? !mac_zero(id->mac) && (id->mac[0] & 0x01u) == 0u : mac_zero(id->mac);
    /* A credential only with has_cred, and then not blank: all 0x00 or all
     * 0xFF is an empty or erased field, not a value (#59). */
    bool cred_ok = id->has_cred ? !store_all_are(id->cred, STORE_ID_CRED_LEN, 0x00)
                                      && !store_all_are(id->cred, STORE_ID_CRED_LEN, 0xFF)
                                : store_all_are(id->cred, STORE_ID_CRED_LEN, 0x00);
    bool made_ok = !id->is_generated || (!id->has_mac && !id->has_cred);
    /* tado's OUI first, in stored order (docs/build.md P4). */
    return n >= 3u && n <= STORE_ID_SERIAL_MAX && id->eui64[0] == 0x00 && id->eui64[1] == 0x1B
           && id->eui64[2] == 0xC5 && mac_ok && cred_ok && made_ok;
}

bool store_id_pack(const struct store_id *id,
                   uint8_t                p[STORE_ID_LEN_MAX],
                   uint16_t              *version,
                   uint16_t              *len) {
    memset(p, 0, STORE_ID_LEN_MAX);
    *version = 0;
    *len     = 0;
    if (!store_id_valid(id)) {
        return false;
    }
    memcpy(p, id->serial, strlen(id->serial));
    memcpy(p + STORE_ID_SERIAL_MAX, id->eui64, 8u);
    memcpy(p + ID_MAC_OFF, id->mac, 6u); /* all zero without has_mac */
    if (id->is_generated) {
        *version = STORE_ID_V4;
        *len     = STORE_ID_LEN_V4;
    } else if (id->has_cred) {
        memcpy(p + ID_CRED_OFF, id->cred, STORE_ID_CRED_LEN);
        *version = STORE_ID_V3;
        *len     = STORE_ID_LEN_V3;
    } else if (id->has_mac) {
        *version = STORE_ID_V2;
        *len     = STORE_ID_LEN_V2;
    } else {
        *version = STORE_ID_V1;
        *len     = STORE_ID_LEN_V1;
    }
    return true;
}

bool store_id_unpack(uint16_t version, const uint8_t *p, struct store_id *out) {
    memset(out, 0, sizeof *out);
    if (version < STORE_ID_V1 || version > STORE_ID_V4) {
        return false;
    }
    memcpy(out->serial, p, STORE_ID_SERIAL_MAX); /* serial[16] stays NUL */
    size_t n = strlen(out->serial);
    for (size_t i = n; i < STORE_ID_SERIAL_MAX; i++) {
        if (p[i] != 0) {
            memset(out, 0, sizeof *out);
            return false; /* padding must be zero: one way to write a serial */
        }
    }
    memcpy(out->eui64, p + STORE_ID_SERIAL_MAX, 8u);
    if (version == STORE_ID_V2) {
        out->has_mac = true;
        memcpy(out->mac, p + ID_MAC_OFF, 6u);
    } else if (version == STORE_ID_V3) {
        /* The MAC is optional here: all zero means none (placeholder MAC,
         * boards/ib01/net.c), as has_mac false packs it. */
        memcpy(out->mac, p + ID_MAC_OFF, 6u);
        out->has_mac  = !mac_zero(out->mac);
        out->has_cred = true;
        memcpy(out->cred, p + ID_CRED_OFF, STORE_ID_CRED_LEN);
    }
    out->is_generated = version == STORE_ID_V4;
    if (!store_id_valid(out)) {
        mbedtls_platform_zeroize(out, sizeof *out);
        return false;
    }
    return true;
}

/* One identity slot: true if it holds a valid record (magic, header, CRC)
 * of version 1 to 4; its payload, version and seq copied. A record's
 * version field holds one value, so at most one of the reads finds it; a
 * slot with another magic is read for its first 4 bytes only (once per
 * version), as by store_slot_load(). Versions 3 and 4 are tried last, so the reads
 * of a slot holding a version 1 or 2 record are those from before #59. */
static bool id_slot(uint32_t addr, uint8_t p[STORE_ID_LEN_MAX], uint16_t *version, uint32_t *seq) {
    if (slot_read(addr, STORE_ID_MAGIC, STORE_ID_V2, p, STORE_ID_LEN_V2, seq)) {
        *version = STORE_ID_V2;
        return true;
    }
    if (slot_read(addr, STORE_ID_MAGIC, STORE_ID_V1, p, STORE_ID_LEN_V1, seq)) {
        *version = STORE_ID_V1;
        return true;
    }
    if (slot_read(addr, STORE_ID_MAGIC, STORE_ID_V3, p, STORE_ID_LEN_V3, seq)) {
        *version = STORE_ID_V3;
        return true;
    }
    if (slot_read(addr, STORE_ID_MAGIC, STORE_ID_V4, p, STORE_ID_LEN_V4, seq)) {
        *version = STORE_ID_V4;
        return true;
    }
    return false;
}

bool store_id_load(struct store_id *out, uint32_t *seq, uint16_t *version) {
    uint8_t  pa[STORE_ID_LEN_MAX], pb[STORE_ID_LEN_MAX];
    uint16_t ra = 0, rb = 0;
    uint32_t sa = 0, sb = 0;
    bool     va = id_slot(STORE_AT_ID, pa, &ra, &sa);
    bool     vb = id_slot(STORE_AT_ID + STORE_SECTOR, pb, &rb, &sb);
    bool     ok = false;
    /* The newest slot of any version, slot A on equal seq (as
     * store_slot_load()); only that one is unpacked. */
    if (vb && (!va || sb > sa)) {
        ok   = store_id_unpack(rb, pb, out);
        *seq = sb;
        ra   = rb;
    } else if (va) {
        ok   = store_id_unpack(ra, pa, out);
        *seq = sa;
    }
    /* Both may hold a credential (#59). */
    mbedtls_platform_zeroize(pa, sizeof pa);
    mbedtls_platform_zeroize(pb, sizeof pb);
    if (!ok) {
        memset(out, 0, sizeof *out);
    }
    if (version) {
        *version = ok ? ra : 0u;
    }
    return ok;
}

/* Is this record's magic, its commit mark, in either slot? */
static bool slots_probe(uint32_t slot_a, uint32_t magic, bool *any) {
    uint8_t a[4], b[4];
    if (!store_port_read(slot_a, a, sizeof a)
        || !store_port_read(slot_a + STORE_SECTOR, b, sizeof b)) {
        return false;
    }
    *any = le_get32(a) == magic || le_get32(b) == magic;
    return true;
}

bool store_id_probe(bool *any) {
    return slots_probe(STORE_AT_ID, STORE_ID_MAGIC, any);
}

/* store_slot_write() with the slot choice over all versions: the newest
 * record of any version stays untouched, and the new seq is above both.
 * store_slot_write() itself sees only records of the version it writes, so
 * a version 2 write next to a single version 1 record would erase that one.
 * The slot rule and the commit steps are store_slot_write()'s
 * (store_slot_pick(), slot_commit()). */
bool store_id_write(const struct store_id *id, uint32_t *seq) {
    uint8_t  p[STORE_ID_LEN_MAX], scratch[STORE_ID_LEN_MAX];
    uint16_t version, len, ra = 0, rb = 0;
    uint32_t sa = 0, sb = 0, target, newest;
    if (!store_id_pack(id, p, &version, &len)) {
        return false;
    }
    bool va = id_slot(STORE_AT_ID, scratch, &ra, &sa);
    bool vb = id_slot(STORE_AT_ID + STORE_SECTOR, scratch, &rb, &sb);
    bool ok = store_slot_pick(STORE_AT_ID, va, sa, vb, sb, &target, &newest)
              && slot_commit(target, STORE_ID_MAGIC, version, p, len, newest, seq);
    mbedtls_platform_zeroize(p, sizeof p);
    mbedtls_platform_zeroize(scratch, sizeof scratch);
    return ok;
}

/* --- Network record -------------------------------------------------------- */
_Static_assert(STORE_NET_LEN == 2u + 1u + 1u + CCM_KEY_LEN + 4u, "network payload layout");
_Static_assert(STORE_NET_LEN <= STORE_REC_PAYLOAD, "network payload fits");

bool store_net_allowed(const struct store_net *n) {
    return txgate_channel_allowed(n->channel) && mac_pan_usable(n->pan_id);
}

bool store_net_load(struct store_net *out, uint32_t *seq) {
    uint8_t p[STORE_NET_LEN];
    bool ok = store_slot_load(STORE_AT_NET, STORE_NET_MAGIC, STORE_NET_VERSION, p, sizeof p, seq);
    if (ok) {
        out->pan_id  = le_get16(p);
        out->channel = p[2];
        memcpy(out->key, p + 4, CCM_KEY_LEN);
        out->counter_floor = le_get32(p + 4 + CCM_KEY_LEN);
        ok                 = p[3] == 0 && store_net_allowed(out);
        if (!ok) {
            mbedtls_platform_zeroize(out, sizeof *out);
        }
    }
    mbedtls_platform_zeroize(p, sizeof p);
    return ok;
}

bool store_net_probe(bool *any) {
    return slots_probe(STORE_AT_NET, STORE_NET_MAGIC, any);
}

bool store_net_write(const struct store_net *n, uint32_t *seq) {
    if (!store_net_allowed(n)) {
        return false;
    }
    uint8_t p[STORE_NET_LEN];
    le_put16(p, n->pan_id);
    p[2] = n->channel;
    p[3] = 0;
    memcpy(p + 4, n->key, CCM_KEY_LEN);
    le_put32(p + 4 + CCM_KEY_LEN, n->counter_floor);
    bool ok = store_slot_write(STORE_AT_NET, STORE_NET_MAGIC, STORE_NET_VERSION, p, sizeof p, seq);
    mbedtls_platform_zeroize(p, sizeof p);
    return ok;
}

bool store_net_commit(const struct store_net *n, struct store_net *out, uint32_t *seq) {
    uint32_t written = 0;
    bool     ok      = store_net_write(n, &written) && store_net_load(out, seq) && *seq == written
              && out->pan_id == n->pan_id && out->channel == n->channel
              && memcmp(out->key, n->key, CCM_KEY_LEN) == 0
              && out->counter_floor == n->counter_floor;
    if (!ok) {
        mbedtls_platform_zeroize(out, sizeof *out);
    }
    return ok;
}

/* --- Counter log ----------------------------------------------------------- */
static const uint32_t ctr_sector[2] = {STORE_AT_CTR, STORE_AT_CTR + STORE_SECTOR};

static struct {
    bool     scanned, found;
    uint32_t max;     /* highest valid entry */
    unsigned max_sec; /* sector holding it (meaningful if found): never erased */
    unsigned cur;     /* sector being appended to (after a scan: max_sec, or A) */
    unsigned next;    /* first slot after the last one not blank in cur */
} ctr;

void store_ctr_forget(void) {
    memset(&ctr, 0, sizeof ctr);
}

static bool ctr_scan(void) {
    unsigned last[2] = {0, 0}; /* one past the last slot not blank */
    store_ctr_forget();
    for (unsigned s = 0; s < 2; s++) {
        uint8_t buf[STORE_XFER_MAX];
        for (unsigned i = 0; i < STORE_CTR_ENTRIES; i += sizeof buf / STORE_CTR_ENTRY) {
            if (!store_port_read(ctr_sector[s] + i * STORE_CTR_ENTRY, buf, sizeof buf)) {
                return false;
            }
            for (unsigned k = 0; k < sizeof buf / STORE_CTR_ENTRY; k++) {
                uint32_t v = le_get32(buf + k * STORE_CTR_ENTRY);
                uint32_t w = le_get32(buf + k * STORE_CTR_ENTRY + 4);
                if (v == 0xFFFFFFFFu && w == 0xFFFFFFFFu) {
                    continue;
                }
                last[s] = i + k + 1u;
                if (v == ~w && (!ctr.found || v > ctr.max)) {
                    ctr.found   = true;
                    ctr.max     = v;
                    ctr.max_sec = s;
                    ctr.cur     = s;
                }
            }
        }
    }
    ctr.next    = last[ctr.cur];
    ctr.scanned = true;
    return true;
}

bool store_ctr_highest(uint32_t *max, bool *found) {
    if (!ctr.scanned && !ctr_scan()) {
        return false;
    }
    *found = ctr.found;
    *max   = ctr.found ? ctr.max : 0;
    return true;
}

/* Append one entry above every entry in the log. */
static bool ctr_append(uint32_t value) {
    if (!ctr.scanned && !ctr_scan()) {
        return false;
    }
    if (ctr.found && value <= ctr.max) {
        return false;
    }
    if (ctr.next >= STORE_CTR_ENTRIES) {
        /* Full: continue in the other sector. Until its first entry is
         * written, the highest one stays readable in this one. If the
         * highest entry is in the other sector (every slot here failed after
         * the last change), erasing it would lose the reservation and let a
         * reboot reuse counters: fail closed instead. The coordinator stops
         * at its limit; the next boot's scan returns to the highest entry's
         * sector, which is full, and erases this one. */
        unsigned other = ctr.cur ^ 1u;
        if (ctr.found && other == ctr.max_sec) {
            return false;
        }
        if (!store_erase_verified(ctr_sector[other])) {
            return false;
        }
        ctr.cur  = other;
        ctr.next = 0;
    }
    uint8_t e[STORE_CTR_ENTRY];
    le_put32(e, value);
    le_put32(e + 4, ~value);
    uint32_t addr = ctr_sector[ctr.cur] + ctr.next * STORE_CTR_ENTRY;
    ctr.next++; /* used even if the write fails: never program a slot twice */
    if (!store_program_verified(addr, e, sizeof e)) {
        return false;
    }
    ctr.found   = true;
    ctr.max     = value;
    ctr.max_sec = ctr.cur;
    return true;
}

#define CTR_TRIES 3u /* a failed slot is skipped, so try the next one */

static bool ctr_append_retry(uint32_t value) {
    for (unsigned t = 0; t < CTR_TRIES; t++) {
        if (ctr_append(value)) {
            return true;
        }
        if (!ctr.scanned) {
            return false; /* cannot even read the log */
        }
    }
    return false;
}

bool store_counter_boot(uint32_t floor, uint32_t *first, uint32_t *limit) {
    uint32_t max;
    bool     found;
    if (!ctr_scan() || !store_ctr_highest(&max, &found)) {
        return false;
    }
    uint32_t start = found && max > floor ? max : floor;
    if (start > UINT32_MAX - STORE_CTR_AHEAD) {
        return false; /* counter space used up: never send again */
    }
    if (!ctr_append_retry(start + STORE_CTR_AHEAD)) {
        return false;
    }
    *first = start;
    *limit = start + STORE_CTR_AHEAD;
    return true;
}

bool store_counter_due(uint32_t next, uint32_t limit) {
    return next > limit || limit - next < STORE_CTR_LOW;
}

bool store_counter_extend(uint32_t next, uint32_t *limit) {
    if (next > *limit) {
        return false; /* cannot happen: the coordinator stops at the limit */
    }
    if (!store_counter_due(next, *limit)) {
        return true;
    }
    if (next > UINT32_MAX - STORE_CTR_AHEAD || !ctr_append_retry(next + STORE_CTR_AHEAD)) {
        return false;
    }
    *limit = next + STORE_CTR_AHEAD;
    return true;
}

/* --- Device list record (#61) ---------------------------------------------- */
_Static_assert(sizeof(struct store_devlist) == STORE_DEVLIST_LEN, "the struct is the payload");
_Static_assert(STORE_DEVLIST_V1_LEN == 524u && STORE_DEVLIST_V2_LEN == 588u
                   && STORE_DEVLIST_LEN == 1100u,
               "device list payload layout");
_Static_assert(STORE_DEVLIST_MAX <= STORE_DEVLIST_RANK, "a rank for every entry");
_Static_assert(STORE_REC_HDR + STORE_DEVLIST_LEN + 4u <= STORE_SECTOR, "record fits a slot");
_Static_assert(STORE_DEVLIST_MAX <= 255u, "the count in one byte");

#define DL_TOTAL (STORE_REC_HDR + STORE_DEVLIST_LEN + 4u) /* 1116 bytes */

static const uint32_t dl_slot[2] = {STORE_AT_DEVLIST, STORE_AT_DEVLIST + STORE_SECTOR};

uint32_t store_crc32_more(uint32_t crc, const uint8_t *p, size_t n) {
    uint32_t c = ~crc;
    while (n--) {
        c ^= *p++;
        for (unsigned b = 0; b < 8; b++) {
            c = (c >> 1) ^ (0xEDB88320u & (0u - (c & 1u)));
        }
    }
    return ~c;
}

bool store_devlist_entry_ok(const uint8_t iid[8]) {
    return iid[0] == 0x02 && iid[1] == 0x1B && iid[2] == 0xC5;
}

/* The first n entries: each a tado device's, none twice, and the removed
 * ones ranked 1 to R, each rank once. */
static bool dl_entries_ok(const uint8_t (*iid)[8], const uint8_t *flags, unsigned n) {
    uint64_t ranks   = 0;
    unsigned removed = 0;
    for (unsigned i = 0; i < n; i++) {
        if (!store_devlist_entry_ok(iid[i])) {
            return false;
        }
        for (unsigned j = 0; j < i; j++) {
            if (memcmp(iid[i], iid[j], 8) == 0) {
                return false;
            }
        }
        unsigned r = flags[i] & STORE_DEVLIST_RANK;
        if (r > n || (r && (ranks >> (r - 1u) & 1u))) {
            return false;
        }
        if (r) {
            ranks |= (uint64_t)1 << (r - 1u);
            removed++;
        }
    }
    /* R ranks, all below R + 1: exactly 1 to R. */
    return removed == 0u || ranks >> (removed - 1u) == 1u;
}

bool store_devlist_valid(const struct store_devlist *l) {
    return l->n <= STORE_DEVLIST_MAX && store_all_are(l->rsv, sizeof l->rsv, 0x00)
           && dl_entries_ok(l->iid, l->flags, l->n)
           && store_all_are(
               (const uint8_t *)l->iid + 8u * l->n, 8u * (STORE_DEVLIST_MAX - l->n), 0x00)
           && store_all_are(l->flags + l->n, STORE_DEVLIST_MAX - l->n, 0x00)
           && store_all_are(
               (const uint8_t *)l->serial + 8u * l->n, 8u * (STORE_DEVLIST_MAX - l->n), 0x00);
}

/* Byte off of the payload store_devlist_save(l, n) writes. */
static uint8_t dl_byte(const struct store_devlist *l, unsigned n, size_t off) {
    if (off < STORE_DEVLIST_ID) {
        return l->net_id[off];
    }
    if (off == STORE_DEVLIST_ID) {
        return (uint8_t)n;
    }
    if (off < STORE_DEVLIST_ID + 4u) {
        return 0;
    }
    if (off < STORE_DEVLIST_V1_LEN) {
        size_t e = (off - STORE_DEVLIST_ID - 4u) / 8u;
        return e < n ? l->iid[e][(off - STORE_DEVLIST_ID - 4u) % 8u] : 0u;
    }
    if (off < STORE_DEVLIST_V2_LEN) {
        size_t e = off - STORE_DEVLIST_V1_LEN;
        return e < n ? l->flags[e] : 0u;
    }
    size_t e = (off - STORE_DEVLIST_V2_LEN) / 8u;
    return e < n ? l->serial[e][(off - STORE_DEVLIST_V2_LEN) % 8u] : 0u;
}

/* The payload length of a record version, 0 for one we do not read. */
static size_t dl_len(uint16_t ver) {
    return ver == 1u   ? STORE_DEVLIST_V1_LEN
           : ver == 2u ? STORE_DEVLIST_V2_LEN
           : ver == 3u ? STORE_DEVLIST_LEN
                       : 0u;
}

/* One slot, read in chunks: true if it holds a record of this kind (magic,
 * version 1, 2 or 3 with its length, CRC-32); *seq its seq. Reads only the
 * magic of a slot that is not ours. Optionally on the way: the payload
 * into *out (garbage on false; what an older version lacks, flags and
 * serials, 0), a compare with what store_devlist_save(expect, expect_n)
 * writes (false if any byte differs, and for an older record also if
 * expect holds a nonzero byte past its end: the record must then be
 * rewritten as version 3), and the payload's first 12 bytes into head
 * (net_id, n, rsv). */
static bool dl_scan(uint32_t                    addr,
                    uint32_t                   *seq,
                    struct store_devlist       *out,
                    const struct store_devlist *expect,
                    unsigned                    expect_n,
                    uint8_t                     head[STORE_DEVLIST_ID + 4u]) {
    uint8_t hdr[STORE_REC_HDR], buf[STORE_XFER_MAX];
    if (!store_port_read(addr, hdr, 4u) || le_get32(hdr) != STORE_DEVLIST_MAGIC) {
        return false;
    }
    if (!store_port_read(addr, hdr, sizeof hdr)) {
        return false;
    }
    uint16_t ver = le_get16(hdr + 4);
    size_t   len = dl_len(ver);
    if (len == 0u || le_get16(hdr + 6) != len) {
        return false;
    }
    uint32_t crc  = store_crc32_more(0, hdr, sizeof hdr);
    bool     same = true;
    if (out) {
        memset((uint8_t *)out + len, 0, STORE_DEVLIST_LEN - len); /* an older record lacks it */
    }
    for (size_t off = len; expect && off < STORE_DEVLIST_LEN; off++) {
        same = same && dl_byte(expect, expect_n, off) == 0u;
    }
    for (size_t off = 0; off < len; off += sizeof buf) {
        size_t k = len - off < sizeof buf ? len - off : sizeof buf;
        if (!store_port_read(addr + STORE_REC_HDR + (uint32_t)off, buf, k)) {
            return false;
        }
        crc = store_crc32_more(crc, buf, k);
        if (out) {
            memcpy((uint8_t *)out + off, buf, k);
        }
        if (off == 0u && head) {
            memcpy(head, buf, STORE_DEVLIST_ID + 4u);
        }
        for (size_t i = 0; expect && i < k; i++) {
            same = same && buf[i] == dl_byte(expect, expect_n, off + i);
        }
    }
    uint8_t c[4];
    if (!store_port_read(addr + STORE_REC_HDR + (uint32_t)len, c, sizeof c) || le_get32(c) != crc) {
        return false;
    }
    *seq = le_get32(hdr + 8);
    return same;
}

/* At a boot: a read that fails once must not cost the home its device list, so
 * a slot that gives no record is read once more. */
static bool dl_read(uint32_t addr, uint32_t *seq, struct store_devlist *out) {
    return dl_scan(addr, seq, out, NULL, 0, NULL) || dl_scan(addr, seq, out, NULL, 0, NULL);
}

bool store_devlist_load(struct store_devlist *out, uint32_t *seq) {
    uint32_t sa = 0, sb = 0, s = 0;
    bool     va = dl_read(dl_slot[0], &sa, NULL);
    bool     vb = dl_read(dl_slot[1], &sb, NULL);
    /* The newest (slot A on equal seq, as store_slot_load()), read again
     * into *out: the only buffer of its size. If it can't be read any more,
     * the older one, as if it had not been readable from the start. */
    unsigned newest = vb && (!va || sb > sa) ? 1u : 0u;
    bool     ok     = (va || vb) && dl_read(dl_slot[newest], &s, out);
    if (!ok && va && vb) {
        ok = dl_read(dl_slot[1u - newest], &s, out);
    }
    ok = ok && store_devlist_valid(out);
    if (ok) {
        *seq = s;
    } else {
        memset(out, 0, sizeof *out);
    }
    return ok;
}

/* Program the record (header with seq, payload of store_devlist_save(l, n),
 * CRC-32) into the erased sector target, everything but the magic first,
 * then the magic, in chunks that never cross a page. */
static bool dl_program(uint32_t target, const struct store_devlist *l, unsigned n, uint32_t seq) {
    uint8_t hdr[STORE_REC_HDR], buf[STORE_XFER_MAX], c[4];
    le_put32(hdr, STORE_DEVLIST_MAGIC);
    le_put16(hdr + 4, STORE_DEVLIST_VERSION);
    le_put16(hdr + 6, STORE_DEVLIST_LEN);
    le_put32(hdr + 8, seq);
    uint32_t crc = store_crc32_more(0, hdr, sizeof hdr);
    for (size_t off = 0; off < STORE_DEVLIST_LEN; off += sizeof buf) {
        size_t k = STORE_DEVLIST_LEN - off < sizeof buf ? STORE_DEVLIST_LEN - off : sizeof buf;
        for (size_t i = 0; i < k; i++) {
            buf[i] = dl_byte(l, n, off + i);
        }
        crc = store_crc32_more(crc, buf, k);
    }
    le_put32(c, crc);
    for (size_t off = 4u; off < DL_TOTAL;) {
        size_t room = STORE_PAGE - (target + off) % STORE_PAGE;
        size_t k    = DL_TOTAL - off < sizeof buf ? DL_TOTAL - off : sizeof buf;
        k           = k < room ? k : room;
        for (size_t i = 0; i < k; i++) {
            size_t o = off + i;
            buf[i]   = o < STORE_REC_HDR ? hdr[o]
                       : o < STORE_REC_HDR + STORE_DEVLIST_LEN
                           ? dl_byte(l, n, o - STORE_REC_HDR)
                           : c[o - STORE_REC_HDR - STORE_DEVLIST_LEN];
        }
        if (!store_program_verified(target + (uint32_t)off, buf, k)) {
            return false;
        }
        off += k;
    }
    return store_program_verified(target, hdr, 4u); /* the commit mark */
}

bool store_devlist_save(const struct store_devlist *l, unsigned n, bool *wrote, uint32_t *seq) {
    *wrote = false;
    if (n > STORE_DEVLIST_MAX || !dl_entries_ok(l->iid, l->flags, n)) {
        return false;
    }
    uint8_t  head[STORE_DEVLIST_ID + 4u] = {0};
    uint32_t sa = 0, sb = 0, s = 0, target, newest;
    bool     va = dl_scan(dl_slot[0], &sa, NULL, NULL, 0, NULL);
    bool     vb = dl_scan(dl_slot[1], &sb, NULL, NULL, 0, NULL);
    if (va || vb) {
        /* What a boot would load: the newest valid record. */
        uint32_t at = vb && (!va || sb > sa) ? dl_slot[1] : dl_slot[0];
        if (dl_scan(at, &s, NULL, l, n, head)) {
            return true; /* it holds exactly this list: no erase (wear) */
        }
        if (n == 0u
            && (memcmp(head, l->net_id, STORE_DEVLIST_ID) != 0 || head[STORE_DEVLIST_ID] == 0u)) {
            return true; /* another network's, or none listed: no device for this one */
        }
    } else if (n == 0u) {
        return true; /* no record: no device */
    }
    if (!store_slot_pick(dl_slot[0], va, sa, vb, sb, &target, &newest)) {
        return false;
    }
    *wrote = true;
    if (!store_erase_verified(target) || !dl_program(target, l, n, newest + 1u)) {
        return false;
    }
    /* Read back as a boot would read it: the target, with this list, and
     * the newest (the other slot's seq is at most newest). */
    if (!dl_scan(target, &s, NULL, l, n, NULL) || s != newest + 1u) {
        return false;
    }
    *seq = s;
    return true;
}

bool store_devlist_erase(void) {
    bool a = store_erase_verified(dl_slot[0]);
    bool b = store_erase_verified(dl_slot[1]);
    return a && b;
}

/* --- Factory reset ------------------------------------------------------------- */
bool store_factory_reset(void) {
    /* Network first: see store.h. */
    static const uint32_t order[] = {
        STORE_AT_NET, STORE_AT_NET + STORE_SECTOR, STORE_AT_CTR, STORE_AT_CTR + STORE_SECTOR};
    bool ok = true;
    for (unsigned i = 0; ok && i < sizeof order / sizeof order[0]; i++) {
        ok = store_erase_verified(order[i]);
    }
    store_ctr_forget(); /* the log is read again before its next use */
    return ok;
}

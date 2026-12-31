/* The two records of a server in external flash: the config ETag (#59) and the
 * server's address and certificate (#93). See server_records.h. */
#include "server/server_records.h"

#include "le.h"
#include "store.h"
#include "store_layout.h"
#include "store_record.h"

#include <string.h>

/* --- Config ETag record (#59) --------------------------------------------- */
_Static_assert(STORE_ETAG_LEN == 1u + 1u + 2u + STORE_ETAG_MAX, "ETag payload layout");
_Static_assert(STORE_ETAG_LEN <= STORE_REC_PAYLOAD, "ETag payload fits");
_Static_assert(sizeof(((struct store_etag *)0)->tag) == STORE_ETAG_MAX, "ETag bytes");

bool store_etag_valid(const struct store_etag *e) {
    return e->len <= STORE_ETAG_MAX
           && store_all_are(e->tag + e->len, STORE_ETAG_MAX - e->len, 0x00);
}

bool store_etag_same(const struct store_etag *a, const struct store_etag *b) {
    return a->len == b->len && memcmp(a->tag, b->tag, STORE_ETAG_MAX) == 0;
}

bool store_etag_load(struct store_etag *out, uint32_t *seq) {
    uint8_t p[STORE_ETAG_LEN];
    memset(out, 0, sizeof *out);
    bool ok =
        store_slot_load(STORE_AT_ETAG, STORE_ETAG_MAGIC, STORE_ETAG_VERSION, p, sizeof p, seq);
    if (ok) {
        out->len = p[0];
        memcpy(out->tag, p + 4, STORE_ETAG_MAX);
        ok = p[1] == 0 && p[2] == 0 && p[3] == 0 && store_etag_valid(out);
        if (!ok) {
            memset(out, 0, sizeof *out);
        }
    }
    return ok;
}

bool store_etag_save(const struct store_etag *e, bool *wrote, uint32_t *seq) {
    *wrote = false;
    if (!store_etag_valid(e)) {
        return false;
    }
    struct store_etag cur;
    uint32_t          cur_seq = 0;
    /* What a boot would load now; none if there is no valid record. */
    (void)store_etag_load(&cur, &cur_seq);
    if (store_etag_same(&cur, e)) {
        return true; /* nothing to change: no erase (wear) */
    }
    uint8_t p[STORE_ETAG_LEN] = {0};
    p[0]                      = e->len;
    memcpy(p + 4, e->tag, STORE_ETAG_MAX);
    uint32_t written = 0;
    *wrote           = true;
    bool ok =
        store_slot_write(STORE_AT_ETAG, STORE_ETAG_MAGIC, STORE_ETAG_VERSION, p, sizeof p, &written)
        && store_etag_load(&cur, seq) && *seq == written && store_etag_same(&cur, e);
    return ok;
}

/* --- Server record (#93) ---------------------------------------------------- */
#define SRV_HDR   8u                                   /* port, host_len, 0, ca_len, 0 */
#define SRV_HOST  SRV_HDR                              /* host field offset */
#define SRV_CA    (SRV_HOST + STORE_SRV_HOST_FIELD)    /* CA field offset */
#define SRV_TOTAL (STORE_REC_HDR + STORE_SRV_LEN + 4u) /* 1624 bytes */
_Static_assert(STORE_SRV_LEN == 1608u && SRV_CA + STORE_SRV_CA_MAX == STORE_SRV_LEN,
               "server payload layout");
_Static_assert(SRV_TOTAL <= STORE_SECTOR, "server record fits a slot");
_Static_assert(STORE_SRV_HOST_MAX < STORE_SRV_HOST_FIELD && STORE_SRV_HOST_MAX <= 255u,
               "host length in one byte, NUL inside the field");
_Static_assert(STORE_SRV_CA_MAX <= 0xFFFFu && STORE_SRV_CA_MIN <= STORE_SRV_CA_MAX,
               "CA length in two bytes");

static const uint32_t srv_slot[2] = {STORE_AT_SRV, STORE_AT_SRV + STORE_SECTOR};

static bool ldh(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
}

bool store_srv_host_ok(const char *host) {
    size_t n = 0, label = 0;
    for (; n < STORE_SRV_HOST_FIELD && host[n] != '\0'; n++) {
        char c = host[n];
        if (c == '.') {
            if (label == 0u || host[n - 1u] == '-') {
                return false; /* empty label, or one ending with a hyphen */
            }
            label = 0;
        } else if (!ldh(c) || (label == 0u && c == '-')) {
            return false;
        } else {
            label++; /* at most 63 (RFC 1123): the whole name is (below) */
        }
    }
    /* NUL inside the field; at least one character; the last label not
     * empty (no trailing dot) and not ending with a hyphen. */
    return n < STORE_SRV_HOST_FIELD && n >= 1u && n <= STORE_SRV_HOST_MAX && label != 0u
           && host[n - 1u] != '-';
}

bool store_srv_ca_shape_ok(const uint8_t *ca, size_t ca_len) {
    if (ca_len < STORE_SRV_CA_MIN || ca_len > STORE_SRV_CA_MAX || ca[0] != 0x30u) {
        return false;
    }
    /* X.690 8.1.3: definite length, short form below 0x80, else 0x81 or
     * 0x82 and that many length bytes (DER: the shortest form). */
    size_t body;
    size_t hdr;
    if (ca[1] < 0x80u) {
        body = ca[1];
        hdr  = 2u;
    } else if (ca[1] == 0x81u && ca[2] >= 0x80u) {
        body = ca[2];
        hdr  = 3u;
    } else if (ca[1] == 0x82u && ca[2] != 0u) {
        body = ((size_t)ca[2] << 8) | ca[3];
        hdr  = 4u;
    } else {
        return false;
    }
    return hdr + body == ca_len;
}

bool store_srv_valid(const struct store_srv *s) {
    if (s->port == 0u || !store_srv_host_ok(s->host)) {
        return false;
    }
    size_t n = strlen(s->host); /* < STORE_SRV_HOST_FIELD: store_srv_host_ok() */
    return store_all_are((const uint8_t *)s->host + n, STORE_SRV_HOST_FIELD - n, 0x00)
           && store_srv_ca_shape_ok(s->ca, s->ca_len)
           && store_all_are(s->ca + s->ca_len, STORE_SRV_CA_MAX - s->ca_len, 0x00);
}

/* Byte off of the payload store_srv_write(s) writes. s is valid, so the
 * host and CA fields are already zero after their contents. */
static uint8_t srv_byte(const struct store_srv *s, size_t off) {
    switch (off) {
        case 0:
            return (uint8_t)(s->port & 0xFFu);
        case 1:
            return (uint8_t)(s->port >> 8);
        case 2:
            return (uint8_t)strlen(s->host);
        case 4:
            return (uint8_t)(s->ca_len & 0xFFu);
        case 5:
            return (uint8_t)(s->ca_len >> 8);
        default:
            break;
    }
    if (off < SRV_HOST) {
        return 0; /* bytes 3, 6, 7 */
    }
    if (off < SRV_CA) {
        return (uint8_t)s->host[off - SRV_HOST];
    }
    return s->ca[off - SRV_CA];
}

/* One slot, read in chunks: true if it holds a record of this kind (magic,
 * version, length, CRC-32); *seq its seq. *blank: the slot's first
 * STORE_REC_HDR bytes read back all 0xFF (erased, never written); false
 * also if that read failed. Reads only those bytes of a slot that is not
 * ours. Optionally on the way: the payload into *out (header fields
 * parsed, not checked; garbage on false) or a compare with what
 * store_srv_write(expect) writes (false if any byte differs). */
static bool srv_scan(uint32_t                addr,
                     bool                   *blank,
                     uint32_t               *seq,
                     struct store_srv       *out,
                     const struct store_srv *expect) {
    uint8_t hdr[STORE_REC_HDR], buf[STORE_XFER_MAX], ph[SRV_HDR] = {0};
    *blank = false;
    if (!store_port_read(addr, hdr, sizeof hdr)) {
        return false;
    }
    *blank = store_all_are(hdr, sizeof hdr, 0xFF);
    if (le_get32(hdr) != STORE_SRV_MAGIC || le_get16(hdr + 4) != STORE_SRV_VERSION
        || le_get16(hdr + 6) != STORE_SRV_LEN) {
        return false;
    }
    uint32_t crc  = store_crc32_more(0, hdr, sizeof hdr);
    bool     same = true;
    for (size_t off = 0; off < STORE_SRV_LEN; off += sizeof buf) {
        size_t k = STORE_SRV_LEN - off < sizeof buf ? STORE_SRV_LEN - off : sizeof buf;
        if (!store_port_read(addr + STORE_REC_HDR + (uint32_t)off, buf, k)) {
            return false;
        }
        crc = store_crc32_more(crc, buf, k);
        for (size_t i = 0; i < k; i++) {
            size_t o = off + i;
            if (out) {
                if (o < SRV_HOST) {
                    ph[o] = buf[i];
                } else if (o < SRV_CA) {
                    out->host[o - SRV_HOST] = (char)buf[i];
                } else {
                    out->ca[o - SRV_CA] = buf[i];
                }
            }
            if (expect) {
                same = same && buf[i] == srv_byte(expect, o);
            }
        }
    }
    uint8_t c[4];
    if (!store_port_read(addr + STORE_REC_HDR + STORE_SRV_LEN, c, sizeof c) || le_get32(c) != crc) {
        return false;
    }
    if (out) {
        out->port   = le_get16(ph);
        out->ca_len = le_get16(ph + 4);
        /* The reserved bytes and host_len must match what a write gives:
         * one way to write each record. host_len is checked against the
         * host itself by the caller (store_srv_valid() needs it NUL
         * terminated, which the host field's last byte being 0 ensures). */
        same = same && ph[3] == 0u && ph[6] == 0u && ph[7] == 0u
               && out->host[STORE_SRV_HOST_FIELD - 1u] == '\0'
               && ph[2] == (uint8_t)strlen(out->host);
    }
    *seq = le_get32(hdr + 8);
    return same;
}

enum store_srv_result store_srv_load(struct store_srv *out, uint32_t *seq) {
    uint32_t              sa = 0, sb = 0, s = 0;
    bool                  ea = false, eb = false, m = false;
    bool                  va = srv_scan(srv_slot[0], &ea, &sa, NULL, NULL);
    bool                  vb = srv_scan(srv_slot[1], &eb, &sb, NULL, NULL);
    enum store_srv_result r;
    if (!va && !vb) {
        /* Nothing valid: "no record" only if both headers are erased, so
         * a damaged record (a flipped bit in its magic, a write cut after
         * its header) is never taken for none (server_cfg.h: no fallback
         * to the build values then). */
        r = ea && eb ? STORE_SRV_NONE : STORE_SRV_BAD;
    } else {
        /* The newest (slot A on equal seq, as store_slot_load()), read
         * again into *out: the only buffer of its size. */
        bool ok = srv_scan(vb && (!va || sb > sa) ? srv_slot[1] : srv_slot[0], &m, &s, out, NULL)
                  && store_srv_valid(out);
        r = ok ? STORE_SRV_OK : STORE_SRV_BAD;
    }
    if (r == STORE_SRV_OK) {
        *seq = s;
    } else {
        memset(out, 0, sizeof *out);
    }
    return r;
}

/* Program the record (header with seq, payload of store_srv_write(s),
 * CRC-32) into the erased sector target, everything but the magic first,
 * then the magic, in chunks that never cross a page. */
static bool srv_program(uint32_t target, const struct store_srv *s, uint32_t seq) {
    uint8_t hdr[STORE_REC_HDR], buf[STORE_XFER_MAX], c[4];
    le_put32(hdr, STORE_SRV_MAGIC);
    le_put16(hdr + 4, STORE_SRV_VERSION);
    le_put16(hdr + 6, STORE_SRV_LEN);
    le_put32(hdr + 8, seq);
    uint32_t crc = store_crc32_more(0, hdr, sizeof hdr);
    for (size_t off = 0; off < STORE_SRV_LEN; off += sizeof buf) {
        size_t k = STORE_SRV_LEN - off < sizeof buf ? STORE_SRV_LEN - off : sizeof buf;
        for (size_t i = 0; i < k; i++) {
            buf[i] = srv_byte(s, off + i);
        }
        crc = store_crc32_more(crc, buf, k);
    }
    le_put32(c, crc);
    for (size_t off = 4u; off < SRV_TOTAL;) {
        size_t room = STORE_PAGE - (target + off) % STORE_PAGE;
        size_t k    = SRV_TOTAL - off < sizeof buf ? SRV_TOTAL - off : sizeof buf;
        k           = k < room ? k : room;
        for (size_t i = 0; i < k; i++) {
            size_t o = off + i;
            buf[i]   = o < STORE_REC_HDR                   ? hdr[o]
                       : o < STORE_REC_HDR + STORE_SRV_LEN ? srv_byte(s, o - STORE_REC_HDR)
                                                           : c[o - STORE_REC_HDR - STORE_SRV_LEN];
        }
        if (!store_program_verified(target + (uint32_t)off, buf, k)) {
            return false;
        }
        off += k;
    }
    return store_program_verified(target, hdr, 4u); /* the commit mark */
}

bool store_srv_write(const struct store_srv *s, uint32_t *seq) {
    if (!store_srv_valid(s)) {
        return false;
    }
    uint32_t sa = 0, sb = 0, got = 0, target, newest;
    bool     ea, eb, m;
    bool     va = srv_scan(srv_slot[0], &ea, &sa, NULL, NULL);
    bool     vb = srv_scan(srv_slot[1], &eb, &sb, NULL, NULL);
    if (!store_slot_pick(srv_slot[0], va, sa, vb, sb, &target, &newest)
        || !store_erase_verified(target) || !srv_program(target, s, newest + 1u)) {
        return false;
    }
    /* Read back as a boot would read it: the target, with this record, and
     * the newest (the other slot's seq is at most newest). */
    if (!srv_scan(target, &m, &got, NULL, s) || got != newest + 1u) {
        return false;
    }
    if (seq) {
        *seq = got;
    }
    return true;
}

#ifndef SERVER_RECORDS_H
#define SERVER_RECORDS_H

/* The two records of a server in external flash, in the format and by the rules
 * of radio/store.h: the config ETag record (#59) and the server record (#93).
 * The board says where they are (store_layout.h: STORE_AT_ETAG, STORE_AT_SRV);
 * one without a server has neither. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* --- Config ETag record (#59) --------------------------------------------- */
/* The ETag of the last config the server sent in answer to
 * GET d/<IB>/config, sent back with the next GET as stock does (#59;
 * docs/boards/ib01/design.md "Implementation: config ETag
 * record (#59)"), at STORE_AT_ETAG in its own writable area
 * (boards/ib01/flash_layout.h). The stock bridge keeps it as attribute 0x015a,
 * 8 bytes, in its external-flash configuration page, and clears it to
 * FF x 8 on a 4.xx answer other than 4.01 (P8.2 research, #59) [D].
 *
 * A CoAP ETag is 1 to 8 opaque bytes (RFC 7252 5.10.6, Table 4). len 0
 * means no ETag: never stored, or cleared. No record, or a damaged one,
 * also means no ETag: the cost of a lost ETag is one full config transfer
 * (2.05 instead of 2.03), never a wrong config. Not secret.
 *
 * A firmware from before #59 never reads, erases or programs these
 * sectors (its flash driver has no area there). */
#define STORE_ETAG_MAGIC   0x31475445u /* "ETG1" */
#define STORE_ETAG_VERSION 1u
#define STORE_ETAG_MAX     8u  /* RFC 7252 5.10.6: an ETag is at most 8 bytes */
#define STORE_ETAG_LEN     12u /* len u8 | 0 u8 | 0 u16 | etag[8], zero after len */

struct store_etag {
    uint8_t len; /* 0: none */
    uint8_t tag[STORE_ETAG_MAX];
};

/* len at most STORE_ETAG_MAX and every byte of tag from len on zero (one
 * way to write each value, so equal ETags compare equal as structs). */
bool store_etag_valid(const struct store_etag *e);
/* Same length and bytes. Both must be valid. */
bool store_etag_same(const struct store_etag *a, const struct store_etag *b);

/* The newest valid record's ETag (highest seq, slot A on equal seq), true
 * and *seq set if there is one; otherwise *out is none (len 0) and false.
 * A record whose payload store_etag_valid() refuses (or with a reserved
 * byte not zero) gives false, and an older slot is not used in its place,
 * as for the identity. */
bool store_etag_load(struct store_etag *out, uint32_t *seq);

/* Make the record hold e, with as few writes as possible (#59, wear: the
 * sectors are erased only when the ETag really changes):
 *   - e already what a boot would load (the newest valid record holds e,
 *     or e is none and there is no valid record): nothing is written,
 *     *wrote false, true;
 *   - otherwise one slotted-record write (radio/store.h "Power-cut rules"),
 *     *wrote true, then a load as a boot would do it: true only if the
 *     newest valid record is the one just written (its seq, *seq) and
 *     holds e.
 * False without any flash access for an e store_etag_valid() refuses
 * (*wrote false). On a write that failed or was cut, a boot loads the old
 * ETag or the new one, never anything else, or none if the record was
 * damaged; any of them is safe (see above). Must run with the ETag area
 * selected on the bridge (protocols/server/etag.c). */
bool store_etag_save(const struct store_etag *e, bool *wrote, uint32_t *seq);

/* --- Server record (#93) ---------------------------------------------------- */
/* The tanoclo server the bridge connects to: host, port and the trust
 * anchor of its certificate (#93: one generic
 * release binary; docs/boards/ib01/design.md "Server record (#93)"), at STORE_AT_SRV. Written by
 * the host provisioning tool only (tools/server/), which links this file and calls
 * store_srv_write() against an image of the two sectors; the firmware only loads it (both sectors
 * lie in no writable area of boards/ib01/flash_layout.h, so boards/ib01/mx25r.c panics on a write
 * there). Not secret: the host goes into the log, the CA is a public certificate.
 *
 * Payload, version 1, 1608 bytes, every multi-byte field little endian:
 *   port u16 | host_len u8 | 0 u8 | ca_len u16 | 0 u16 |
 *   host[64] (host_len ASCII bytes, zero after) |
 *   ca[1536] (ca_len bytes, one X.509 certificate in DER, zero after)
 * Larger than STORE_REC_PAYLOAD: read and written in STORE_XFER_MAX
 * chunks with the CRC-32 computed on the way, as the device list record;
 * the slot rule and the commit steps are the slotted record's
 * (radio/store.h "Power-cut rules": the magic is programmed last).
 *
 * Limits [I]: the host is at most 63 characters, as lwIP looks up a name
 * shorter than DNS_MAX_NAME_LENGTH (64) only (boards/ib01/lwipopts.h;
 * vendor/lwip/src/core/dns.c dns_gethostbyname_addrtype()); the CA is at
 * most 1536 bytes, about 2.4 times tado's root (639 B DER) and 3.7 times
 * the bench CA (410 B) (docs/boards/ib01/design.md "Heap in tado mode"). This build's
 * mbedTLS verifies ECDSA on P-256 only (boards/ib01/tado_mbedtls_config.h), so
 * the CA must carry a P-256 key; the store does not parse it (protocols/server/tls.c
 * does, and fails closed). */
#define STORE_SRV_MAGIC      0x31565253u /* "SRV1" */
#define STORE_SRV_VERSION    1u
#define STORE_SRV_HOST_MAX   63u   /* characters */
#define STORE_SRV_HOST_FIELD 64u   /* bytes in the payload, zero after the host */
#define STORE_SRV_CA_MIN     128u  /* smaller than any certificate with a P-256 key and signature */
#define STORE_SRV_CA_MAX     1536u /* bytes */
#define STORE_SRV_LEN        (8u + STORE_SRV_HOST_FIELD + STORE_SRV_CA_MAX) /* 1608 */

struct store_srv {
    uint16_t port;                       /* 1..65535 */
    uint16_t ca_len;                     /* STORE_SRV_CA_MIN..STORE_SRV_CA_MAX */
    char     host[STORE_SRV_HOST_FIELD]; /* NUL terminated, zero after the NUL */
    uint8_t  ca[STORE_SRV_CA_MAX];       /* DER, ca_len bytes, zero after */
};

/* A host name the bridge may connect to: 1 to STORE_SRV_HOST_MAX
 * characters (so no label is longer than RFC 1123's 63), labels of
 * letters, digits and hyphens, separated by
 * single dots, a label never starting or ending with a hyphen, no dot at
 * either end (RFC 1123 2.1). An IPv4 address in dotted form passes; the
 * firmware's TCP is IPv4 only (protocols/server/tls.c), so ':' never does. Not
 * NUL-terminated within STORE_SRV_HOST_FIELD bytes: refused. */
bool store_srv_host_ok(const char *host);
/* Shape of one DER certificate: ca_len in STORE_SRV_CA_MIN..MAX, an outer
 * SEQUENCE (0x30) whose definite length (short form, 0x81 or 0x82) covers
 * exactly ca_len bytes. Does not parse the certificate. */
bool store_srv_ca_shape_ok(const uint8_t *ca, size_t ca_len);
/* port not 0, store_srv_host_ok(host), every byte of host after its NUL
 * zero, store_srv_ca_shape_ok(), every byte of ca from ca_len on zero (one
 * way to write each record, so equal records compare equal as structs). */
bool store_srv_valid(const struct store_srv *s);

enum store_srv_result {
    STORE_SRV_NONE, /* no record: the first STORE_REC_HDR bytes of both slots are
                       blank (0xFF): never provisioned, or erased */
    STORE_SRV_OK,   /* *out is the newest valid record */
    STORE_SRV_BAD,  /* anything else: the newest valid record is refused by
                       store_srv_valid(); or no slot holds a valid record (magic,
                       version, length, CRC-32) but one is not blank (a damaged
                       record, another version, other data); or a read failed */
};

/* The newest valid record (magic, version, length, CRC-32; highest seq,
 * slot A on equal seq, as store_slot_load()). STORE_SRV_OK only if
 * store_srv_valid() accepts it; a newest record that is refused gives
 * STORE_SRV_BAD, and an older slot is not used in its place, as for the
 * identity. A record of another version is not ours (not valid), as for
 * the identity: the other slot's is used if valid. *out is all zero
 * unless STORE_SRV_OK; *seq set on STORE_SRV_OK. Reads only the first
 * STORE_REC_HDR bytes of a slot that is not ours. */
enum store_srv_result store_srv_load(struct store_srv *out, uint32_t *seq);
/* Host provisioning tool only: on the bridge, boards/ib01/mx25r.c panics on a
 * write to the server record sectors. Writes a new generation into the
 * older or invalid slot (erase, check blank, everything but the magic,
 * then the magic, each chunk read back) and reads it back as a boot would:
 * true only if it is then the newest valid record, equal to *s. Refuses a
 * record store_srv_valid() refuses, without any flash access. */
bool store_srv_write(const struct store_srv *s, uint32_t *seq);

#endif

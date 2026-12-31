#ifndef TLS_H
#define TLS_H

#include "lwip/ip_addr.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* A TLS 1.2 client: one connection at a time, ECDHE-ECDSA-AES128-GCM-SHA256 on
 * P-256. The other end's certificate is always checked, against the certificate
 * that the caller trusts and the name or address it asked for. What is at the
 * other end is the caller's business. For the bridge's own task alone, no
 * locking. A board builds one of the versions: tls_lwip.c.
 *
 * The handshake runs one mbedTLS step per tls_poll() call, so the task
 * can do its other work between the P-256 operations. */

enum tls_state {
    TLS_IDLE,       /* nothing open */
    TLS_CONNECTING, /* TCP SYN sent */
    TLS_HANDSHAKE,  /* TCP up, TLS handshake running */
    TLS_OPEN,       /* ready for tls_read() and tls_write() */
    TLS_FAILED,     /* closed by the peer or an error; call tls_close() */
};

struct tls_date {
    int year, mon, day, hour, min, sec; /* UTC, month and day from 1 */
};
/* Whether a certificate that is valid until then is refused, asked for each one
 * of the chain; depth 0 is the other end's own. */
typedef bool (*tls_expired_fn)(const struct tls_date *until, int depth);

/* Whom to trust. */
struct tls_trust {
    const uint8_t *ca;     /* one certificate in DER, or PEM */
    size_t         ca_len; /* PEM: with its NUL */
    bool           ca_is_pem;
    const char    *from;       /* where it is from, for the log */
    tls_expired_fn is_expired; /* NULL: no dates are checked */
};

/* Once, before the first tls_open(). The certificate is copied, so trust need
 * not stay. False without a certificate or if it does not parse: nothing can
 * be opened then. */
bool tls_setup(const struct tls_trust *trust);

/* Start a connection. host is the name the certificate must carry (a DNS
 * name or an address literal, matched against subjectAltName). False if
 * one is open already or tls_setup() did not succeed. */
bool tls_open(const ip_addr_t *ip, uint16_t port, const char *host);

/* Advance the connection. Returns the state; *busy is set when the
 * handshake made progress and the caller should call again soon. */
enum tls_state tls_poll(bool *busy);

/* The handshake is running, which needs more heap than anything else. */
bool tls_handshaking(void);

/* Application data. tls_read: bytes read, 0 if none waiting, -1 if the
 * connection failed or the peer closed it. tls_write: bytes taken (then
 * call again with the rest), 0 if the TCP send buffer is full (call again
 * later with the same data), -1 on failure. */
int tls_read(uint8_t *buf, size_t len);
int tls_write(const uint8_t *buf, size_t len);

/* Send close_notify if open, close or abort TCP, free everything. Safe in
 * any state. */
void tls_close(void);

/* Last mbedTLS or lwIP error and where it came from, for the log. */
const char *tls_error(int *code);

#endif

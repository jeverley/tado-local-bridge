/* Which certificate the server must have (server_trust.h). */
#include "server_trust.h"

#include "log.h"
#include "provision.h"
#include "server_cfg.h"
#include "server_mode.h"
#include "tls.h"
#if SERVER_MODE_TADO
#include "cloud_guard.h"
#include "session.h"
#endif

#if SERVER_MODE_TADO
/* Certificate expiry in tado mode (#46; plan gap 4, docs/history/direct-cloud-plan.md).
 * The bridge has no RTC, and its time comes from the cloud's GET time after
 * the handshake. So from the second connection of a boot on, each certificate
 * of the chain, the pinned root included, must not have expired at the time
 * the cloud gave in an earlier session (session_unix_time()); the first
 * connection after a restart is not checked. Expiry only, why:
 * cloud_guard_expired(). After a refusal the session tries again after its
 * backoff. */
static bool is_expired(const struct tls_date *t, int depth) {
    uint32_t now;
    if (!session_unix_time(&now)
        || !cloud_guard_expired(t->year, t->mon, t->day, t->hour, t->min, t->sec, now)) {
        return false;
    }
    LOG("tls: certificate at depth %d expired %04d-%02d-%02d %02d:%02d:%02d UTC, before the "
        "time the cloud gave in an earlier session (unix %lu): refused",
        depth,
        t->year,
        t->mon,
        t->day,
        t->hour,
        t->min,
        t->sec,
        (unsigned long)now);
    return true;
}
#endif

/* The trust anchor (#93, server_cfg.h): the server record's CA (one certificate
 * in DER) if there is a valid record, else the PEM built in (SERVER_CA_PEM; in
 * tado mode tado's pinned root), else none. Never both: with a record a CA
 * built in is not used. */
bool server_trust_setup(void) {
    struct tls_trust trust = {0};
    if (server_cfg_ca_der(&trust.ca, &trust.ca_len)) {
        trust.from = "server record";
    } else {
#ifdef PROVISION_CA_PEM
        static const char pem[] = PROVISION_CA_PEM;
        trust.ca                = (const uint8_t *)pem;
        trust.ca_len            = sizeof pem;
        trust.ca_is_pem         = true;
        trust.from              = "built in";
#else
        LOG("tls: no trust anchor: no server record (tools/server/provision.sh) and none built in "
            "(SERVER_CA_PEM in config/local.cmake, docs/build.md P4)");
        return false;
#endif
    }
#if SERVER_MODE_TADO
    trust.is_expired = is_expired;
#endif
    if (!tls_setup(&trust)) {
        return false;
    }
#if SERVER_MODE_TADO
    LOG("tls: certificate expiry checked against the cloud's time from the second connection "
        "of a boot on, not on the first (no clock before it)");
#endif
    return true;
}

/* Host test for which certificate the server must have
 * (protocols/server/server_trust.c, included whole): built for tanoclo with none built in,
 * and for tado's cloud with its own. That TLS keeps to it is in test_tls_trust.c. */
#include "server_mode.h"
#if SERVER_MODE_TADO
#define PROVISION_CA_PEM "built-in PEM"
#endif
#include "../../protocols/server/server_trust.c"

#include "test.h"

#include <string.h>

static bool             has_record, sets_up;
static unsigned         setups;
static struct tls_trust given;

void log_printf(const char *fmt, ...) {
    (void)fmt;
}
bool server_cfg_ca_der(const uint8_t **der, size_t *len) {
    static const uint8_t ca[] = {0x30, 0x01, 0x02};
    if (has_record) {
        *der = ca;
        *len = sizeof ca;
    }
    return has_record;
}
bool tls_setup(const struct tls_trust *trust) {
    setups++;
    given = *trust;
    return sets_up;
}
#if SERVER_MODE_TADO
static bool     has_time;
static uint32_t unix_now;
bool            session_unix_time(uint32_t *now) {
    *now = unix_now;
    return has_time;
}
#endif

int main(void) {
    /* The record's certificate, and never the one built in beside it. */
    has_record = sets_up = true;
    CHECK(server_trust_setup());
    CHECK_EQ(setups, 1);
    CHECK_EQ(given.ca_len, 3);
    CHECK(given.ca[0] == 0x30 && !given.ca_is_pem);
    CHECK(strcmp(given.from, "server record") == 0);
    /* One that does not parse is not replaced by another. */
    sets_up = false;
    CHECK(!server_trust_setup());
    CHECK_EQ(setups, 2);
    CHECK(strcmp(given.from, "server record") == 0);

    has_record = false;
    sets_up    = true;
#if SERVER_MODE_TADO
    CHECK(server_trust_setup());
    CHECK(given.ca_is_pem && strcmp((const char *)given.ca, PROVISION_CA_PEM) == 0);
    CHECK_EQ(given.ca_len, sizeof PROVISION_CA_PEM); /* with its NUL */
    /* Expiry, once the cloud has given the time: 2027-03-05 23:59:59 UTC. */
    const struct tls_date until = {2027, 3, 5, 23, 59, 59};
    CHECK(given.is_expired != NULL);
    unix_now = 1804291200u;
    CHECK(!given.is_expired(&until, 0));
    has_time = true;
    CHECK(given.is_expired(&until, 0));
    CHECK(given.is_expired(&until, 2));
    unix_now--;
    CHECK(!given.is_expired(&until, 0));
#else
    /* None at all: refused, without a word to TLS. */
    CHECK(!server_trust_setup());
    CHECK_EQ(setups, 2);
    CHECK(given.is_expired == NULL); /* tanoclo's own certificate: no dates */
#endif
    return TEST_REPORT(SERVER_MODE_TADO ? "test_server_trust_tado" : "test_server_trust_tanoclo");
}

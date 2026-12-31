#ifndef SERVER_TRUST_H
#define SERVER_TRUST_H

#include <stdbool.h>

/* Sets up TLS (network/tls.h) to trust the server that is configured, and no
 * other. Once server_cfg_src() is settled and before server_cfg_ca_done().
 * False, logged, if there is no certificate to trust or it does not parse:
 * nothing connects then. */
bool server_trust_setup(void);

#endif

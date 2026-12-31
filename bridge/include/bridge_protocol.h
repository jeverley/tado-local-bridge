#ifndef BRIDGE_PROTOCOL_H
#define BRIDGE_PROTOCOL_H

/* What a local protocol, such as HomeKit or Matter, provides, and the board calls.
 * An image has one at most, and one with none has protocols/no_protocol.c. What a
 * protocol uses is bridge.h, bridge_manage.h, bridge_records.h, bridge_apps.h and
 * board_system.h. All are called from the framework's task but
 * protocol_reset_request(). */

#include <stdbool.h>
#include <stdint.h>

/* Once, when there are random numbers and the key-value store is ready, and before the
 * network is up: a protocol then makes what it needs on the first start. */
void protocol_start(void);

/* Every pass of the task's loop, after the network's input and timers. has_address:
 * the home network gave the bridge an address; the protocol starts serving at the
 * first one. True if another pass may find more to do at once. */
bool protocol_poll(uint32_t now_ms, bool has_address);

/* Milliseconds until the protocol's next timer, for the task's wait; UINT32_MAX if
 * none. */
uint32_t protocol_next_ms(uint32_t now_ms);

/* The bridge's address changed: mDNS announces again. */
void protocol_address_changed(void);

/* The flash's task, a reset: asks the framework's task to clear the protocol's keys
 * and pairings and to stop it. What the owner pairs with, such as a code on a label,
 * stays. With everything, as for a factory reset, what the bridge framework keeps goes
 * too (storage/snapshot.h): the zones, what was learned about the devices, and the
 * time zone. Once bridge_kvs_reset_is_applied(), bridge_reset() finishes it. */
void protocol_reset_request(bool everything);

#endif

/* What the board calls on a local protocol (bridge/include/bridge_protocol.h), in an
 * image that has none: the framework then only keeps its model, shows the status page
 * and, with no server, runs the home. An image with a protocol builds that protocol's
 * own calls instead. */
#include "bridge.h"
#include "bridge_protocol.h"

void protocol_start(void) {}

bool protocol_poll(uint32_t now_ms, bool has_address) {
    (void)has_address;
    if (bridge_kvs_reset_is_pending()) {
        bridge_kvs_reset_apply(now_ms);
    }
    return false;
}

uint32_t protocol_next_ms(uint32_t now_ms) {
    (void)now_ms;
    return UINT32_MAX;
}

void protocol_address_changed(void) {}

/* What a protocol of an earlier image kept goes with either reset (bridge_reset()). */
void protocol_reset_request(bool everything) {
    static const uint8_t drop[] = {BRIDGE_KVS_DOMAIN_FRAMEWORK};
    bridge_kvs_reset_request(drop, everything ? sizeof drop : 0u);
}

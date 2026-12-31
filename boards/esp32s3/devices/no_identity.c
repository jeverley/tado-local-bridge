/* The pretend devices need no identity, and there is nowhere to keep one. */
#include "board_interface.h"
#include "devices.h"

enum bridge_identity_state board_identity_get(const struct store_id **out) {
    *out = NULL;
    return BRIDGE_IDENTITY_NONE;
}
bool board_identity_generate(void) {
    return false;
}
void devices_identity_get(struct bridge_info *out) {
    (void)out; /* all of it is 0 */
}

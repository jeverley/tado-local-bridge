/* The bridge's identity on this board, with every radio: tado never gave it one, so
 * its owner can have one made up (docs/config-page.md). */
#include "board_identity.h"
#include "board_interface.h"
#include "bridge.h"
#include "devices.h"

#include "identity.h"
#include "storage.h"

#include "esp_log.h"
#include "esp_system.h"

#include <stdio.h>

#define RESTART_MS      1500u  /* for the answer to the page */
#define RESTART_MOST_MS 10000u /* for a change that came meanwhile to be saved */

static bool     restarts;
static uint32_t restart_from_ms, clock_ms;

enum bridge_identity_state board_identity_get(const struct store_id **out) {
    *out = identity();
    switch (identity_state()) {
        case IDENTITY_PENDING:
            return BRIDGE_IDENTITY_PENDING;
        case IDENTITY_OK:
            return BRIDGE_IDENTITY_READY;
        default:
            return BRIDGE_IDENTITY_NONE;
    }
}

/* The radio's task reads its records at its start. After that, without an identity,
 * it writes none, so the bridge's task can. */
static bool can_generate(void) {
    return board_devices_is_ready() && identity_is_blank();
}

void devices_info_get(struct bridge_info *out) {
    const struct store_id *id = identity();
    snprintf(out->serial, sizeof out->serial, "%s", id != NULL ? id->serial : "");
    out->is_generated = id != NULL && id->is_generated;
    out->can_generate = can_generate();
    out->sends        = RADIO_TX_ALLOWED ? BRIDGE_SENDS_CAN : BRIDGE_SENDS_NEVER;
}

bool board_identity_generate(void) {
    if (!can_generate()) {
        return false;
    }
    storage_identity_allow(true);
    restarts = identity_make();
    storage_identity_allow(false);
    restart_from_ms = clock_ms;
    return restarts;
}

void board_identity_poll(uint32_t now_ms) {
    clock_ms                = now_ms;
    const uint32_t since_ms = now_ms - restart_from_ms;
    if (restarts && since_ms >= (bridge_is_saved() ? RESTART_MS : RESTART_MOST_MS)) {
        ESP_LOGW("bridge", "restarts, as it has a new identity");
        esp_restart();
    }
}

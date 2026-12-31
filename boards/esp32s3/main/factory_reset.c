/* The factory reset (factory_reset.h). */
#include "factory_reset.h"

#include "../devices/radio/store_layout.h"
#include "board_interface.h"
#include "settings.h"
#include "update.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_task_wdt.h"

#include <string.h>

#define TAG        "reset"
#define RESTART_MS 1500u /* for the answer to the page */

static bool     restarts, has_from;
static uint32_t from_ms;

static const esp_partition_t *find(const char *name) {
    return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, name);
}

static bool is_blank(const esp_partition_t *p, uint32_t at) {
    uint8_t b[256];
    for (uint32_t end = at + p->erase_size; at < end; at += sizeof b) {
        if (esp_partition_read(p, at, b, sizeof b) != ESP_OK) {
            return false;
        }
        for (unsigned i = 0; i < sizeof b; i++) {
            if (b[i] != 0xFF) {
                return false;
            }
        }
    }
    return true;
}

/* A unit at a time, as all of it takes seconds. It stops at one that did not go: the message
 * counter comes after the network, whose key may never be used with a counter that starts again. */
static bool erase(const esp_partition_t *p, uint32_t from) {
    bool ok = p != NULL;
    for (uint32_t at = from; ok && at < p->size; at += p->erase_size) {
        ok = esp_partition_erase_range(p, at, p->erase_size) == ESP_OK && is_blank(p, at);
        ESP_ERROR_CHECK(esp_task_wdt_reset());
    }
    return ok;
}

/* The settings storage goes page by page, and the note with one of them. So before that step
 * another mark is made in the radio's partition, in the network's place, which is empty by then.
 * The identity before it may be kept. */
#define MARK_AT STORE_AT_NET
static const char MARK[16] = "factory reset 1";

static bool mark_is_there(const esp_partition_t *radio) {
    char is[sizeof MARK];
    return radio != NULL && esp_partition_read(radio, MARK_AT, is, sizeof is) == ESP_OK
           && memcmp(is, MARK, sizeof is) == 0;
}
static bool all_settings_erase(const esp_partition_t *radio) {
    return settings_erase()
           && esp_partition_erase_range(radio, MARK_AT, radio->erase_size) == ESP_OK;
}

void factory_reset_run(void) {
    const esp_partition_t *radio   = find("radio");
    uint8_t                keep    = 0;
    const bool             goes_on = mark_is_there(radio);
    if (!goes_on && !settings_reset_is_asked(&keep)) {
        return;
    }
    const bool keep_wifi = keep & BRIDGE_KEEP_WIFI, keep_identity = keep & BRIDGE_KEEP_IDENTITY;
    ESP_LOGW(TAG,
             "factory reset: %s%s%s",
             goes_on ? "goes on" : "erases everything",
             keep_wifi ? ", keeps the Wi-Fi details" : "",
             keep_identity ? ", keeps the identity" : "");
    bool ok = true;
    if (!goes_on) {
        /* Both, also if one fails. */
        ok = erase(radio, keep_identity ? STORE_AT_NET : STORE_AT_ID);
        ok = erase(find("bridge"), 0) && ok;
        ok = ok && (keep_wifi || esp_partition_write(radio, MARK_AT, MARK, sizeof MARK) == ESP_OK);
    }
    if (ok && (keep_wifi ? settings_clear_but_wifi() : all_settings_erase(radio))) {
        ESP_LOGW(TAG, "factory reset: done");
    } else {
        ESP_LOGE(TAG, "factory reset: the flash could not be erased, again at the next start");
    }
}

bool factory_reset_ask(uint8_t keep) {
    if (!board_image_is_confirmed() || update_is_done() || !settings_reset_ask(keep)) {
        ESP_LOGW(TAG, "factory reset: not now");
        return false;
    }
    ESP_LOGW(TAG, "factory reset: restarts for it");
    restarts = true;
    return true;
}
bool factory_reset_is_asked(void) {
    return restarts;
}
bool board_factory_reset(uint8_t keep) {
    return factory_reset_ask(keep);
}

void factory_reset_poll(uint32_t now_ms) {
    if (restarts && !has_from) {
        has_from = true;
        from_ms  = now_ms;
    } else if (restarts && now_ms - from_ms >= RESTART_MS) {
        esp_restart();
    }
}

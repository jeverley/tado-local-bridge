/* The factory reset (factory_reset.h). */
#include "factory_reset.h"

#include "board_interface.h"
#include "settings.h"
#include "update.h"

#include "esp_log.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_task_wdt.h"

#define TAG        "reset"
#define RESTART_MS 1500u /* for the answer to the page */

static bool     restarts, has_from;
static uint32_t from_ms;

/* A unit at a time, as all of it takes seconds. */
static bool erase(const char *name) {
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_ANY, name);
    bool ok = p != NULL;
    for (uint32_t at = 0; ok && at < p->size; at += p->erase_size) {
        ok = esp_partition_erase_range(p, at, p->erase_size) == ESP_OK;
        ESP_ERROR_CHECK(esp_task_wdt_reset());
    }
    return ok;
}

void factory_reset_run(void) {
    bool keep_wifi;
    if (!settings_reset_is_asked(&keep_wifi)) {
        return;
    }
    ESP_LOGW(TAG, "factory reset: erases everything%s", keep_wifi ? " but the Wi-Fi details" : "");
    /* The radio's records first: without them the bridge has no network and no identity. */
    if (erase("radio") && erase("bridge") && settings_clear(keep_wifi)) {
        ESP_LOGW(TAG, "factory reset: done");
    } else {
        ESP_LOGE(TAG, "factory reset: the flash could not be erased, again at the next start");
    }
}

bool factory_reset_ask(bool keep_wifi) {
    restarts = board_image_is_confirmed() && !update_is_done() && settings_reset_ask(keep_wifi);
    has_from = false;
    ESP_LOGW(TAG, "factory reset: %s", restarts ? "restarts for it" : "not now");
    return restarts;
}
bool board_factory_reset(bool keep_wifi) {
    return factory_reset_ask(keep_wifi);
}

void factory_reset_poll(uint32_t now_ms) {
    if (restarts && !has_from) {
        has_from = true;
        from_ms  = now_ms;
    } else if (restarts && now_ms - from_ms >= RESTART_MS) {
        esp_restart();
    }
}

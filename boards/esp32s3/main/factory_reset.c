/* The factory reset (factory_reset.h). */
#include "factory_reset.h"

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

/* A unit at a time, as all of it takes seconds. */
static bool erase(const esp_partition_t *p) {
    bool ok = p != NULL;
    for (uint32_t at = 0; ok && at < p->size; at += p->erase_size) {
        ok = esp_partition_erase_range(p, at, p->erase_size) == ESP_OK;
        ESP_ERROR_CHECK(esp_task_wdt_reset());
    }
    return ok;
}

/* The settings storage goes page by page, and the note with one of them. So before that step
 * another mark is made, at the start of the radio's partition, which is empty by then. */
static const char MARK[16] = "factory reset 1";

static bool mark_is_there(const esp_partition_t *radio) {
    char is[sizeof MARK];
    return radio != NULL && esp_partition_read(radio, 0, is, sizeof is) == ESP_OK
           && memcmp(is, MARK, sizeof is) == 0;
}
static bool all_settings_erase(const esp_partition_t *radio) {
    return settings_erase() && esp_partition_erase_range(radio, 0, radio->erase_size) == ESP_OK;
}

void factory_reset_run(void) {
    const esp_partition_t *radio     = find("radio");
    bool                   keep_wifi = false;
    const bool             goes_on   = mark_is_there(radio);
    if (!goes_on && !settings_reset_is_asked(&keep_wifi)) {
        return;
    }
    ESP_LOGW(TAG, "factory reset: erases everything%s", keep_wifi ? " but the Wi-Fi details" : "");
    bool ok = true;
    if (!goes_on) {
        /* Both, also if one fails. */
        ok = erase(radio);
        ok = erase(find("bridge")) && ok;
        ok = ok && (keep_wifi || esp_partition_write(radio, 0, MARK, sizeof MARK) == ESP_OK);
    }
    if (ok && (keep_wifi ? settings_clear_but_wifi() : all_settings_erase(radio))) {
        ESP_LOGW(TAG, "factory reset: done");
    } else {
        ESP_LOGE(TAG, "factory reset: the flash could not be erased, again at the next start");
    }
}

bool factory_reset_ask(bool keep_wifi) {
    if (!board_image_is_confirmed() || update_is_done() || !settings_reset_ask(keep_wifi)) {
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

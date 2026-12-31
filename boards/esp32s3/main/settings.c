/* The settings storage (settings.h). */
#include "settings.h"
#include "bridge_manage.h"

#include "bridge.h"

#include "esp_attr.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include <string.h>

#define TAG      "settings"
#define SAVE_MS  10000u
#define SPACE    "network"
#define WIFI     "wifi"
#define PASSWORD "setup"
#define RESET    "reset" /* its own space, with one value of the same name */

#if CONFIG_BRIDGE_NETWORK_WIFI
_Static_assert(sizeof CONFIG_BRIDGE_WIFI_NAME <= WIFI_NAME_MAX,
               "a Wi-Fi name has 32 bytes at most");
_Static_assert(sizeof CONFIG_BRIDGE_WIFI_PASSWORD <= WIFI_PASSWORD_MAX,
               "a password has 63 at most");
#endif

void settings_start(void) {
    esp_err_t e = nvs_flash_init();
    if (e == ESP_ERR_NVS_NO_FREE_PAGES || e == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        /* It cannot be read any more, so nothing is lost that is not lost already. */
        ESP_LOGW(TAG, "the storage starts again, empty: %s", esp_err_to_name(e));
        e = nvs_flash_erase();
        e = e != ESP_OK ? e : nvs_flash_init();
    }
    if (e != ESP_OK) {
        ESP_LOGE(TAG, "no storage: %s", esp_err_to_name(e));
    }
}

static bool blob_read(const char *name, void *out, size_t n) {
    nvs_handle_t h;
    size_t       is = n;
    bool         ok = false;
    if (nvs_open(SPACE, NVS_READONLY, &h) == ESP_OK) {
        ok = nvs_get_blob(h, name, out, &is) == ESP_OK && is == n;
        nvs_close(h);
    }
    return ok;
}

static bool blob_write(const char *name, const void *p, size_t n) {
    nvs_handle_t h;
    bool         ok = false;
    if (nvs_open(SPACE, NVS_READWRITE, &h) == ESP_OK) {
        ok = nvs_set_blob(h, name, p, n) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    return ok;
}

bool settings_wifi_get(struct wifi_details *out) {
    if (blob_read(WIFI, out, sizeof *out) && memchr(out->name, '\0', sizeof out->name) != NULL
        && memchr(out->password, '\0', sizeof out->password) != NULL) {
        return true;
    }
    memset(out, 0, sizeof *out);
#if CONFIG_BRIDGE_NETWORK_WIFI
    memcpy(out->name, CONFIG_BRIDGE_WIFI_NAME, sizeof CONFIG_BRIDGE_WIFI_NAME);
    memcpy(out->password, CONFIG_BRIDGE_WIFI_PASSWORD, sizeof CONFIG_BRIDGE_WIFI_PASSWORD);
#endif
    return out->name[0] != '\0';
}

bool settings_wifi_set(const struct wifi_details *d) {
    return blob_write(WIFI, d, sizeof *d);
}

bool settings_setup_password_get(char out[SETUP_PASSWORD_MAX]) {
    static const char SIGNS[] = "abcdefghjkmnpqrstuvwxyz23456789-"; /* none that look alike */
    _Static_assert(sizeof SIGNS == 33u, "32 signs, all as likely");
    if (blob_read(PASSWORD, out, SETUP_PASSWORD_MAX)
        && memchr(out, '\0', SETUP_PASSWORD_MAX) == out + SETUP_PASSWORD_MAX - 1u) {
        return true;
    }
    uint8_t r[SETUP_PASSWORD_MAX - 1u];
    esp_fill_random(r, sizeof r);
    for (unsigned i = 0; i < sizeof r; i++) {
        out[i] = SIGNS[r[i] % 32u];
    }
    out[sizeof r] = '\0';
    return blob_write(PASSWORD, out, SETUP_PASSWORD_MAX);
}

/* --- The factory reset --------------------------------------------------------------- */
#define RESET_IS_ASKED 1u /* and what it keeps is added to that */
#define RESET_KEEPS    (BRIDGE_KEEP_WIFI | BRIDGE_KEEP_IDENTITY)

bool settings_reset_ask(uint8_t keep) {
    nvs_handle_t h;
    bool         ok = false;
    if (nvs_open(RESET, NVS_READWRITE, &h) == ESP_OK) {
        ok = nvs_set_u8(h, RESET, (uint8_t)(RESET_IS_ASKED + (keep & RESET_KEEPS))) == ESP_OK
             && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    return ok;
}

bool settings_reset_is_asked(uint8_t *keep) {
    nvs_handle_t h;
    uint8_t      v = 0;
    if (nvs_open(RESET, NVS_READONLY, &h) == ESP_OK) {
        (void)nvs_get_u8(h, RESET, &v); /* 0 if there is none */
        nvs_close(h);
    }
    const bool is = v >= RESET_IS_ASKED && v <= RESET_IS_ASKED + RESET_KEEPS;
    *keep         = is ? (uint8_t)(v - RESET_IS_ASKED) : 0u;
    return is;
}

static bool space_clear(const char *name) {
    nvs_handle_t h;
    bool         ok = false;
    if (nvs_open(name, NVS_READWRITE, &h) == ESP_OK) {
        ok = nvs_erase_all(h) == ESP_OK && nvs_commit(h) == ESP_OK;
        nvs_close(h);
    }
    return ok;
}

/* The next space that has to go, whoever's it is. False if there is none. One without a name is
 * damage that no handle reaches. */
static bool space_find(char name[NVS_NS_NAME_MAX_SIZE]) {
    nvs_iterator_t it    = NULL;
    bool           found = false;
    for (esp_err_t e = nvs_entry_find(NVS_DEFAULT_PART_NAME, NULL, NVS_TYPE_ANY, &it);
         e == ESP_OK && !found;
         e = nvs_entry_next(&it)) {
        nvs_entry_info_t info;
        if (nvs_entry_info(it, &info) == ESP_OK && info.namespace_name[0] != '\0'
            && strcmp(info.namespace_name, RESET) != 0 && strcmp(info.namespace_name, SPACE) != 0) {
            strlcpy(name, info.namespace_name, NVS_NS_NAME_MAX_SIZE);
            found = true;
        }
    }
    nvs_release_iterator(it);
    return found;
}

#define SPACES_MAX 254u /* that NVS can have */

bool settings_clear_but_wifi(void) {
    char name[NVS_NS_NAME_MAX_SIZE];
    for (unsigned i = 0; i < SPACES_MAX && space_find(name); i++) {
        if (!space_clear(name)) {
            return false;
        }
    }
    return space_clear(RESET);
}

bool settings_erase(void) {
    return nvs_flash_erase() == ESP_OK && nvs_flash_init() == ESP_OK; /* it closes it first */
}

/* Any other value is what the memory had when the power came on. */
#define ASKED 0x5E7A5CEDu
static RTC_NOINIT_ATTR uint32_t asked;

void settings_restart(uint32_t now_ms, uint32_t since_ms) {
    if (bridge_is_saved() || now_ms - since_ms >= SAVE_MS) {
        esp_restart();
    }
}

void settings_setup_ask(void) {
    asked = ASKED;
}
bool settings_setup_is_asked(void) {
    const bool is = asked == ASKED;
    asked         = 0;
    return is;
}

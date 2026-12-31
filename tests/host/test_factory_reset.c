/* The ESP32-S3's factory reset (boards/esp32s3/main/factory_reset.c) on a made-up flash, with the
 * power cut before each step: whatever is left then has to be gone after the next start. */
#include "../../boards/esp32s3/main/factory_reset.c"

#include "test.h"

#include <limits.h>
#include <stdlib.h>

#define UNIT  4096u
#define UNITS 8u
#define PAGES 5u /* of the settings storage, which erases itself in their order */

static esp_partition_t parts[2] = {{UNITS * UNIT, UNIT, false}, {4u * UNIT, UNIT, false}};
static uint8_t         flash[2][UNITS * UNIT];
static size_t          worn = SIZE_MAX; /* a unit of the radio's that stays, with no error */
/* What each page of the settings has. */
static bool     page_used[PAGES];
static unsigned note_page, wifi_page;
static bool     has_note, has_wifi, other_used;
static uint8_t  note_keeps;
static bool     has_radio = true;
static unsigned restarts_n;

/* Steps until the power goes: after that nothing changes the flash. */
static int  left = INT_MAX, bad_step = INT_MAX;
static bool step(void) {
    if (left == 0) {
        return false;
    }
    left--;
    return bad_step == INT_MAX || bad_step-- != 0;
}

const esp_partition_t *
esp_partition_find_first(esp_partition_type_t t, esp_partition_subtype_t s, const char *label) {
    CHECK(t == ESP_PARTITION_TYPE_DATA && s == ESP_PARTITION_SUBTYPE_ANY);
    return strcmp(label, "radio") == 0 ? (has_radio ? &parts[0] : NULL) : &parts[1];
}
esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n) {
    memcpy(dst, flash[p - parts] + off, n);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n) {
    if (!step()) {
        return ESP_FAIL;
    }
    for (size_t i = 0; i < n; i++) {
        flash[p - parts][off + i] &= ((const uint8_t *)src)[i];
    }
    return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n) {
    CHECK(off % UNIT == 0 && n == UNIT && off + n <= p->size);
    if (!step()) {
        return ESP_FAIL;
    }
    if (p != &parts[0] || off != worn) {
        memset(flash[p - parts] + off, 0xFF, n);
    }
    return ESP_OK;
}
int esp_task_wdt_reset(void) {
    return 0;
}
void esp_restart(void) {
    restarts_n++;
}

/* --- The settings ---------------------------------------------------------------- */
bool settings_reset_ask(uint8_t keep) {
    if (!step()) {
        return false;
    }
    has_note   = true;
    note_keeps = keep;
    return true;
}
bool settings_reset_is_asked(uint8_t *keep) {
    *keep = has_note ? note_keeps : 0u;
    return has_note;
}
bool settings_clear_but_wifi(void) {
    if (!step()) {
        return false;
    }
    other_used = false;
    if (!step()) {
        return false;
    }
    has_note = false;
    return true;
}
bool settings_erase(void) {
    for (unsigned i = 0; i < PAGES; i++) {
        if (!step()) {
            return false;
        }
        page_used[i] = false;
        has_note     = has_note && i != note_page;
        has_wifi     = has_wifi && i != wifi_page;
    }
    other_used = false;
    return true;
}

static bool confirmed = true, updated;
bool        board_image_is_confirmed(void) {
    return confirmed;
}
bool update_is_done(void) {
    return updated;
}

/* --- The tests ----------------------------------------------------------------------- */
static void fill(void) {
    memset(flash, 0x5A, sizeof flash);
    memset(page_used, true, sizeof page_used);
    has_wifi = other_used = true;
    has_note = restarts = has_from = false;
    left = bad_step = INT_MAX;
}
static bool is_all(const uint8_t *p, size_t n, uint8_t v) {
    return p[0] == v && memcmp(p, p + 1, n - 1u) == 0;
}
static unsigned pages(void) {
    unsigned n = 0;
    for (unsigned i = 0; i < PAGES; i++) {
        n += page_used[i];
    }
    return n;
}
static void check_gone(uint8_t keep) {
    const bool id = keep & BRIDGE_KEEP_IDENTITY, wifi = keep & BRIDGE_KEEP_WIFI;
    CHECK(is_all(flash[0], STORE_AT_NET, id ? 0x5A : 0xFF));
    CHECK(is_all(flash[0] + STORE_AT_NET, STORE_AT_END - STORE_AT_NET, 0xFF));
    CHECK(is_all(flash[1], parts[1].size, 0xFF));
    CHECK(!has_note && !other_used && has_wifi == wifi);
    CHECK_EQ(pages(), wifi ? PAGES : 0);
}

/* Cut before step a, then before step b of the start after it. True if both were cuts. */
static bool cut(uint8_t keep, bool fails, int a, int b) {
    fill();
    CHECK(settings_reset_ask(keep));
    *(fails ? &bad_step : &left) = a;
    factory_reset_run();
    const bool was = fails ? bad_step == INT_MAX || bad_step < 0 : left == 0;
    left           = b;
    bad_step       = INT_MAX;
    factory_reset_run();
    const bool again = left == 0;
    left             = INT_MAX;
    factory_reset_run();
    check_gone(keep);
    /* And no more: the bridge is used again. */
    memset(flash, 0x5A, sizeof flash);
    other_used = true;
    factory_reset_run();
    CHECK(other_used && is_all(flash[0], sizeof flash, 0x5A));
    return was || again;
}

static void test_cuts(void) {
    for (unsigned at = 0; at < 4u; at++) { /* the first and the last page */
        note_page = at % 2u * (PAGES - 1u);
        wifi_page = at / 2u * (PAGES - 1u);
        for (int a = 0; a < 24; a++) {
            for (int b = 0; b < 24; b++) {
                for (uint8_t keep = 0; keep < 4u; keep++) {
                    (void)cut(keep, false, a, b);
                    (void)cut(keep, true, a, b); /* a step fails, and the power stays on */
                }
            }
        }
    }
    CHECK(cut(0, false, 3, 100) && !cut(0, false, 100, 100));
    /* Not asked for: nothing. */
    fill();
    factory_reset_run();
    CHECK(is_all(flash[0], sizeof flash, 0x5A) && has_wifi && pages() == PAGES);
    /* A radio's partition that is missing: the rest goes all the same, but it is not done. */
    fill();
    has_radio = false;
    CHECK(settings_reset_ask(0));
    factory_reset_run();
    CHECK(flash[1][0] == 0xFF && has_note);
    has_radio = true;
}

/* A network that did not go keeps its counter, and the reset is not over. */
static void test_worn(void) {
    for (uint8_t keep = 0; keep < 4u; keep++) {
        for (worn = STORE_AT_NET; worn < STORE_AT_CTR; worn += UNIT) {
            fill();
            CHECK(settings_reset_ask(keep));
            factory_reset_run();
            CHECK(is_all(flash[0] + STORE_AT_CTR, STORE_AT_DEVLIST - STORE_AT_CTR, 0x5A));
            CHECK(is_all(flash[1], parts[1].size, 0xFF) && has_note && has_wifi);
        }
        worn = SIZE_MAX;
        factory_reset_run();
        check_gone(keep);
    }
}

static void test_ask(void) {
    fill();
    confirmed = false;
    CHECK(!factory_reset_ask(0) && !has_note);
    confirmed = true;
    updated   = true;
    CHECK(!factory_reset_ask(0) && !has_note);
    updated = false;
    left    = 0;
    CHECK(!factory_reset_ask(0) && !factory_reset_is_asked());
    left = INT_MAX;
    factory_reset_poll(100);
    CHECK_EQ(restarts_n, 0);
    CHECK(board_factory_reset(BRIDGE_KEEP_IDENTITY) && has_note
          && note_keeps == BRIDGE_KEEP_IDENTITY && factory_reset_is_asked());
    factory_reset_poll(1000);
    factory_reset_poll(2499);
    CHECK_EQ(restarts_n, 0);
    /* The button meanwhile: the later one counts. */
    CHECK(factory_reset_ask(0) && note_keeps == 0);
    factory_reset_poll(2500);
    CHECK_EQ(restarts_n, 1);
}

int main(void) {
    test_cuts();
    test_worn();
    test_ask();
    return TEST_REPORT("test_factory_reset");
}

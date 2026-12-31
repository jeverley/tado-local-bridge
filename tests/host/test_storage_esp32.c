/* The radio's records on the ESP32-S3 (boards/esp32s3/devices/radio/storage.c), with the
 * shared radio/store.c above it and ESP-IDF's partition made up: each record in its place,
 * as boards in use have it, and no write to the identity or outside the partition. */
#include "../../boards/esp32s3/devices/radio/storage.c"

#include "test.h"

#include <string.h>

#define UNIT 4096u
static uint8_t         flash[8u * UNIT];
static esp_partition_t radio = {sizeof flash, UNIT, false};

const esp_partition_t *esp_partition_find_first(esp_partition_type_t    type,
                                                esp_partition_subtype_t subtype,
                                                const char             *label) {
    CHECK(type == ESP_PARTITION_TYPE_DATA && subtype == 0x41 && strcmp(label, "radio") == 0);
    return &radio;
}
esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n) {
    CHECK(p == &radio && off + n <= sizeof flash);
    memcpy(dst, flash + off, n);
    return ESP_OK;
}
esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n) {
    CHECK(p == &radio && off + n <= sizeof flash);
    for (size_t i = 0; i < n; i++) {
        flash[off + i] &= ((const uint8_t *)src)[i];
    }
    return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n) {
    CHECK(p == &radio && off % UNIT == 0 && off + n <= sizeof flash);
    memset(flash + off, 0xFF, n);
    return ESP_OK;
}

/* The units that hold anything, a bit each. */
static unsigned used(void) {
    unsigned u = 0;
    for (size_t i = 0; i < sizeof flash; i++) {
        u |= flash[i] != 0xFF ? 1u << (i / UNIT) : 0u;
    }
    return u;
}

int main(void) {
    struct store_net     net  = {.pan_id = 0x1234, .channel = 16};
    struct store_devlist list = {0};
    struct store_id      id;
    uint32_t             seq;
    uint16_t             version;
    bool                 wrote;
    uint8_t              b[4] = {0};
    memset(flash, 0xFF, sizeof flash);
    memset(net.key, 0x5A, sizeof net.key);
    memset(list.net_id, 0x11, sizeof list.net_id);
    memcpy(list.iid[0], (const uint8_t[8]){0x02, 0x1B, 0xC5, 1, 2, 3, 4, 5}, 8);

    CHECK(!store_net_write(&net, &seq)); /* no partition yet */
    radio.size = 7u * UNIT;
    CHECK(!flash_boot());
    radio.size = sizeof flash;
    CHECK(flash_boot() && used() == 0);

    /* Units 0 and 1 the identity, 2 and 3 the network, 4 and 5 the counter, 6 and 7 the list. */
    CHECK(store_net_write(&net, &seq) && used() == 0x04u);
    CHECK(store_net_write(&net, &seq) && used() == 0x0Cu);
    uint32_t first = 0, limit = 0;
    CHECK(store_counter_boot(0, &first, &limit) && used() == 0x1Cu);
    CHECK(store_devlist_save(&list, 1, &wrote, &seq) && wrote && used() == 0x5Cu);
    list.iid[0][7] = 6;
    CHECK(store_devlist_save(&list, 1, &wrote, &seq) && wrote && used() == 0xDCu);

    /* The identity can be read and not written. */
    CHECK(store_port_read(0, b, sizeof b) && b[0] == 0xFF);
    CHECK(!store_port_program(2u * UNIT - 4u, b, sizeof b) && !store_port_erase(UNIT));
    CHECK(!store_id_load(&id, &seq, &version));
    /* Nothing outside the partition. */
    CHECK(!store_port_read(sizeof flash - 2u, b, sizeof b));
    CHECK(!store_port_read(0xFFFFFFFEu, b, sizeof b));
    CHECK(!store_port_program(sizeof flash, b, sizeof b) && !store_port_erase(sizeof flash));

    /* A reset takes the network and the counter, and leaves the list. */
    CHECK(store_factory_reset() && used() == 0xC0u);
    return TEST_REPORT("test_storage_esp32");
}

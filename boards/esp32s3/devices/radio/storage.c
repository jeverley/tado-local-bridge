/* The radio's records on this board (radio/store.h): the partition "radio", laid
 * out by store_layout.h. */
#include "storage.h"
#include "devlist.h"
#include "radio_internal.h"
#include "store.h"
#include "store_layout.h"

#include "esp_log.h"
#include "esp_partition.h"

static const esp_partition_t *partition;

static bool is_inside(uint32_t addr, size_t n) {
    return partition != NULL && addr < STORE_AT_END && n <= STORE_AT_END - addr;
}

/* The identity is written once, when the owner asks for one, and never by accident. */
static bool identity_allowed;
void        storage_identity_allow(bool on) {
    identity_allowed = on;
}
static bool may_write(uint32_t addr, size_t n) {
    return (addr >= STORE_AT_NET || identity_allowed) && is_inside(addr, n);
}

bool store_port_read(uint32_t addr, uint8_t *dst, size_t n) {
    return is_inside(addr, n) && esp_partition_read(partition, addr, dst, n) == ESP_OK;
}
bool storage_do(const struct storage_work *w) {
    return may_write(w->addr, w->n)
           && (w->src != NULL ? esp_partition_write(partition, w->addr, w->src, w->n)
                              : esp_partition_erase_range(partition, w->addr, w->n))
                  == ESP_OK;
}
bool (*storage_way)(const struct storage_work *w) = storage_do;

bool store_port_program(uint32_t addr, const uint8_t *src, size_t n) {
    return storage_way(&(struct storage_work){.addr = addr, .src = src, .n = n});
}
bool store_port_erase(uint32_t addr) {
    return storage_way(&(struct storage_work){.addr = addr, .n = STORE_SECTOR});
}
void devlist_port_area(bool devlist) {
    (void)devlist; /* may_write() allows every record but the identity */
}

/* --- The flash work of the board (radio/radio_internal.h) -------------------------------- */
bool flash_boot(void) {
    const esp_partition_t *p =
        esp_partition_find_first(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x41, "radio");
    if (p == NULL || p->size != STORE_AT_END || p->erase_size != STORE_SECTOR || p->encrypted) {
        ESP_LOGE("radio", "no usable partition \"radio\": no network (partitions.csv)");
        return false;
    }
    partition = p;
    return true;
}
void flash_check(void) {} /* the chip belongs to ESP-IDF */

/* Nothing asks the radio's task for it: this board's own runs before that task starts
 * (main/factory_reset.c). */
void factory_reset(void) {
    ESP_LOGW("radio", "factory reset: not by this task, nothing erased");
}

/* The framework's part of the flash is the bridge's task's (main/main.c). */
void flash_records_boot(bool flash_ok) {
    (void)flash_ok;
}
bool flash_records_due(uint32_t now_ms) {
    (void)now_ms;
    return false;
}
void flash_records_run(uint32_t now_ms) {
    (void)now_ms;
}
void flash_minute_log(const struct counters *snap, unsigned step) {
    (void)snap, (void)step;
}

/* What boards/esp32s3/devices/radio/storage.c and main/factory_reset.c take from
 * ESP-IDF, for test_storage_esp32.c and test_factory_reset.c. */
#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
    uint32_t size, erase_size;
    bool     encrypted;
} esp_partition_t;
typedef enum { ESP_PARTITION_TYPE_DATA = 1 } esp_partition_type_t;
typedef int esp_partition_subtype_t;
#define ESP_PARTITION_SUBTYPE_ANY 0xff
#define ESP_OK   0
#define ESP_FAIL (-1)
const esp_partition_t *esp_partition_find_first(esp_partition_type_t    type,
                                                esp_partition_subtype_t subtype,
                                                const char             *label);
esp_err_t esp_partition_read(const esp_partition_t *p, size_t off, void *dst, size_t n);
esp_err_t esp_partition_write(const esp_partition_t *p, size_t off, const void *src, size_t n);
esp_err_t esp_partition_erase_range(const esp_partition_t *p, size_t off, size_t n);

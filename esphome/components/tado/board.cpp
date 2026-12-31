// The parts of the board interface (bridge/include/board_interface.h) that ESPHome does in its own
// way: the log, restarts, updates and the factory reset. The others are in ../../idf/tado_board.
#include "esphome/core/application.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <esp_app_desc.h>
#include <esp_heap_caps.h>
#include <esp_ota_ops.h>
#include <esp_system.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

extern "C" {
#include "board_interface.h"
#include "devices.h"

void board_info_get(struct bridge_info *out) {
  const esp_app_desc_t *app = esp_app_get_description();
  memset(out, 0, sizeof *out);
  out->server = "with no server";
  out->up_s = static_cast<uint32_t>(esphome::millis_64() / 1000);
  out->on_trial = !board_image_is_confirmed();
  out->run_st = BRIDGE_IMAGE_PRESENT | BRIDGE_IMAGE_ACTIVE;
  memcpy(out->run_id, app->app_elf_sha256, sizeof out->run_id);
  memcpy(out->build, app->version, std::min(sizeof out->build, sizeof app->version));
  devices_identity_get(out);
}

void board_restart(void) { esphome::App.safe_reboot(); }

enum board_start board_start_reason_get(void) {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:
      return BOARD_START_POWER;
    case ESP_RST_BROWNOUT:
      return BOARD_START_BROWNOUT;
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return BOARD_START_WATCHDOG;
    case ESP_RST_SW:
    case ESP_RST_PANIC:
      return BOARD_START_SOFTWARE;
    default:
      return BOARD_START_UNKNOWN;
  }
}

void board_light_set(bool on) {}

void board_log_write(const char *line) { ESP_LOGI("tado.bridge", "%s", line); }

uint32_t board_ms_get(void) { return esphome::millis(); }

// ESPHome's loop comes round every few milliseconds anyway.
void board_wake(void) {}

static constexpr size_t MEMORY_KEEP = 32768;  // for ESPHome
void *board_memory_borrow(size_t n) {
  return heap_caps_get_free_size(MALLOC_CAP_8BIT) >= n + MEMORY_KEEP ? malloc(n) : nullptr;
}
void board_memory_give_back(void *p) { free(p); }

// ESPHome updates the board, so the config page does not (takes_updates is false).
bool board_update_block(uint32_t num, bool more, const uint8_t *data, size_t len, bool signed_in) { return false; }
bool board_update_is_busy(void) { return false; }
bool board_update_result_take(enum bridge_update_result *rc, char *why, size_t cap) { return false; }
void board_update_cancel(void) {}
size_t board_update_status_get(char *out, size_t cap) {
  if (cap != 0)
    out[0] = '\0';
  return 0;
}
bool board_image_is_confirmed(void) {
  esp_ota_img_states_t state;
  return esp_ota_get_state_partition(esp_ota_get_running_partition(), &state) != ESP_OK ||
         (state != ESP_OTA_IMG_NEW && state != ESP_OTA_IMG_PENDING_VERIFY);
}

// Not in the trial (can_reset is false).
bool board_factory_reset(bool keep_wifi) { return false; }
}

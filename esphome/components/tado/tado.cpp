#include "tado.h"

#include "esphome/components/network/util.h"
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

#include <algorithm>

extern "C" {
#include "board_interface.h"
#include "bridge_network.h"
#include "bridge_protocol.h"
#include "config_page.h"
#include "devices.h"

void web_socket_poll(uint32_t now_ms);  // boards/esp32s3/main/web_socket.c
}

namespace esphome::tado {

static const char *const TAG = "tado";

static constexpr uint32_t CLOCK_AGAIN_MS = 3600000;
static constexpr uint32_t MINUTE_MS = 60000;

void Tado::setup() {
  // The order of boards/esp32s3/main/main.c.
  bridge_flash_boot(true);
  protocol_start();
  bridge_boot();
  devices_start();
  this->minute_ms_ = millis();
}

// ESPHome keeps the time, and the framework has a clock of its own that is set from it.
void Tado::clock_(uint32_t now) {
  uint32_t had;
  const bool known = bridge_clock_get(now, &had);
  if (known && now - this->clock_ms_ < CLOCK_AGAIN_MS)
    return;
  const ESPTime time = this->time_->utcnow();
  if (time.is_valid() && bridge_clock_set(static_cast<uint32_t>(time.timestamp), now)) {
    this->clock_ms_ = now;
    if (!known)
      ESP_LOGI(TAG, "The time is known");
  }
}

void Tado::loop() {
  const uint32_t now = millis();
  this->clock_(now);
  devices_poll(now);
  const bool connected = network::is_connected();
  if (connected)
    web_socket_poll(now);
  protocol_poll(now, connected);
  config_page_poll(now);
  bridge_uplink_poll(now);
  if (board_devices_is_ready())
    bridge_poll(now);
  if (bridge_flash_is_due(now)) {
    const uint32_t begin = millis();
    bridge_flash_run(now);
    this->longest_flash_ms_ = std::max(this->longest_flash_ms_, millis() - begin);
  }
  if (now - this->minute_ms_ >= MINUTE_MS) {
    this->minute_ms_ += MINUTE_MS;
    bridge_minute_log();
    ESP_LOGD(TAG, "Longest write to the flash: %" PRIu32 " ms", this->longest_flash_ms_);
  }
}

void Tado::dump_config() {
  ESP_LOGCONFIG(TAG,
                "tado:\n"
                "  Devices: a pretend valve, no radio\n"
                "  Config page: port %u",
                static_cast<unsigned>(CONFIG_PAGE_PORT));
}

}  // namespace esphome::tado

#pragma once

#include "esphome/components/time/real_time_clock.h"
#include "esphome/core/component.h"

namespace esphome::tado {

/// Runs the bridge framework (bridge/include/bridge_network.h) in ESPHome's loop. Everything that
/// reads the framework or commands it has to run there too.
class Tado : public Component {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  void set_time(time::RealTimeClock *time) { this->time_ = time; }

 protected:
  void clock_(uint32_t now);

  time::RealTimeClock *time_{nullptr};
  uint32_t clock_ms_{0};
  uint32_t minute_ms_{0};
  uint32_t longest_flash_ms_{0};
};

}  // namespace esphome::tado

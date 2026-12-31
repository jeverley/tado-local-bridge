#pragma once

#include "esphome/components/climate/climate.h"
#include "esphome/core/component.h"

namespace esphome::tado {

/// A zone as a thermostat: off, heat (a manual change) and auto (its schedule).
class TadoClimate : public climate::Climate, public Component {
 public:
  void loop() override;
  void dump_config() override;

  void set_zone(uint8_t zone) { this->zone_ = zone; }

 protected:
  climate::ClimateTraits traits() override;
  void control(const climate::ClimateCall &call) override;
  /// Takes over what the framework knows. True if something is new.
  bool read_();

  uint8_t zone_{0};
};

}  // namespace esphome::tado

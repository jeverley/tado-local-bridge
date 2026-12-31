#include "tado_climate.h"

#include "esphome/core/log.h"

#include <cmath>

extern "C" {
#include "bridge.h"
}

namespace esphome::tado {

static const char *const TAG = "tado.climate";

static float from_c100(int32_t c100) { return static_cast<float>(c100) / 100.0f; }

// NAN is a value that is not known, and is the same as another NAN here.
static bool set(float &have, float value) {
  if (have == value || (std::isnan(have) && std::isnan(value)))
    return false;
  have = value;
  return true;
}

climate::ClimateTraits TadoClimate::traits() {
  auto traits = climate::ClimateTraits();
  traits.add_feature_flags(climate::CLIMATE_SUPPORTS_CURRENT_TEMPERATURE |
                           climate::CLIMATE_SUPPORTS_CURRENT_HUMIDITY | climate::CLIMATE_SUPPORTS_ACTION);
  traits.set_supported_modes({climate::CLIMATE_MODE_OFF, climate::CLIMATE_MODE_HEAT, climate::CLIMATE_MODE_AUTO});
  traits.set_visual_min_temperature(from_c100(BRIDGE_TARGET_C100_MIN));
  traits.set_visual_max_temperature(from_c100(BRIDGE_TARGET_C100_MAX));
  traits.set_visual_target_temperature_step(0.5f);
  traits.set_visual_current_temperature_step(0.1f);
  return traits;
}

bool TadoClimate::read_() {
  const struct bridge_zone *z = bridge_zone_get(this->zone_);
  if (z == nullptr)
    return false;
  bool is_new = set(this->current_temperature, (z->flags & BRIDGE_ZONE_HAS_TEMP) ? from_c100(z->temp_c100) : NAN);
  is_new |= set(this->current_humidity, (z->flags & BRIDGE_ZONE_HAS_HUMIDITY) ? from_c100(z->humidity_p100) : NAN);
  is_new |= set(this->target_temperature, z->target_c100 != 0 ? from_c100(z->target_c100) : NAN);
  const climate::ClimateMode mode = !z->heat     ? climate::CLIMATE_MODE_OFF
                                    : z->follows ? climate::CLIMATE_MODE_AUTO
                                                 : climate::CLIMATE_MODE_HEAT;
  const climate::ClimateAction action = !z->heat     ? climate::CLIMATE_ACTION_OFF
                                        : z->heating ? climate::CLIMATE_ACTION_HEATING
                                                     : climate::CLIMATE_ACTION_IDLE;
  is_new |= mode != this->mode || action != this->action;
  this->mode = mode;
  this->action = action;
  return is_new;
}

void TadoClimate::loop() {
  if (this->read_())
    this->publish_state();
}

void TadoClimate::control(const climate::ClimateCall &call) {
  const auto &mode = call.get_mode();
  const auto &target = call.get_target_temperature();
  bool sent = true;
  // A target turns the zone on and is a manual change, so it says nothing beside "off" or "auto".
  if (mode.has_value() && *mode == climate::CLIMATE_MODE_OFF) {
    sent = bridge_command_send(this->zone_, BRIDGE_COMMAND_MODE, 0);
  } else if (mode.has_value() && *mode == climate::CLIMATE_MODE_AUTO) {
    sent = bridge_command_send(this->zone_, BRIDGE_COMMAND_RESUME, 0);
  } else if (target.has_value()) {
    sent = bridge_command_send(this->zone_, BRIDGE_COMMAND_TARGET, lroundf(*target * 100.0f));
  } else if (mode.has_value()) {
    sent = bridge_command_send(this->zone_, BRIDGE_COMMAND_MODE, 1);
  }
  if (!sent)
    ESP_LOGW(TAG, "Zone %u did not take the change", this->zone_);
  // Also when nothing changed: the app may show what it asked for.
  this->read_();
  this->publish_state();
}

void TadoClimate::dump_config() {
  LOG_CLIMATE("", "tado zone", this);
  ESP_LOGCONFIG(TAG, "  Zone: %u", this->zone_);
}

}  // namespace esphome::tado

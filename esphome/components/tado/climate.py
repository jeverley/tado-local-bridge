"""A zone as a thermostat."""

import esphome.codegen as cg
from esphome.components import climate
import esphome.config_validation as cv

from . import CONF_TADO_ID, Tado, tado_ns

DEPENDENCIES = ["tado"]

CONF_ZONE = "zone"

TadoClimate = tado_ns.class_("TadoClimate", climate.Climate, cg.Component)

CONFIG_SCHEMA = (
    climate.climate_schema(TadoClimate)
    .extend(
        {
            cv.GenerateID(CONF_TADO_ID): cv.use_id(Tado),
            # As the config page numbers them (BRIDGE_ZONE_NUMBER_MAX).
            cv.Required(CONF_ZONE): cv.int_range(min=1, max=99),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
)


async def to_code(config):
    var = await climate.new_climate(config)
    await cg.register_component(var, config)
    cg.add(var.set_zone(config[CONF_ZONE]))

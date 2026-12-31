"""tado devices through the bridge framework. A trial with a pretend valve and no radio
(docs/esphome.md)."""

from pathlib import Path

import esphome.codegen as cg
from esphome.components import esp32, socket, time as time_
import esphome.config_validation as cv
from esphome.const import CONF_ID, CONF_PORT, CONF_TIME_ID
import esphome.final_validate as fv

CODEOWNERS = ["@jeverley"]
DEPENDENCIES = ["esp32", "network", "time"]

CONF_TADO_ID = "tado_id"
CONF_CONFIG_PAGE_PORT = "config_page_port"

# This file is in the repository's checkout, whether ESPHome cloned it or it is a local folder.
ROOT = Path(__file__).resolve().parents[3]

# What the framework keeps: 2 + 34 + 32 units of 4 KB (boards/esp32s3/main/storage.c).
STORAGE_SIZE = 0x44000

tado_ns = cg.esphome_ns.namespace("tado")
Tado = tado_ns.class_("Tado", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(Tado),
            cv.GenerateID(CONF_TIME_ID): cv.use_id(time_.RealTimeClock),
            cv.Optional(CONF_CONFIG_PAGE_PORT, default=80): cv.port,
        }
    ).extend(cv.COMPONENT_SCHEMA),
    esp32.only_on_variant(supported=[esp32.VARIANT_ESP32S3]),
    socket.consume_sockets(2, "tado"),
    socket.consume_sockets(1, "tado", socket.SocketType.TCP_LISTEN),
)


def _final_validate(config):
    web = fv.full_config.get().get("web_server")
    if web is not None and web.get(CONF_PORT) == config[CONF_CONFIG_PAGE_PORT]:
        raise cv.Invalid(
            "ESPHome's web_server has this port already",
            path=[CONF_CONFIG_PAGE_PORT],
        )


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_time(await cg.get_variable(config[CONF_TIME_ID])))

    esp32.add_partition("bridge", "data", 0x40, STORAGE_SIZE)
    cg.add_build_flag(f"-DCONFIG_PAGE_PORT={config[CONF_CONFIG_PAGE_PORT]}")
    esp32.add_idf_component(name="bridge", path=str(ROOT / "bridge"))
    esp32.add_idf_component(
        name="tado_board", path=str(ROOT / "esphome" / "idf" / "tado_board")
    )

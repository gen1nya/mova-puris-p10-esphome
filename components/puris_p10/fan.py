import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import fan, sensor

AUTO_LOAD = ["sensor"]
DEPENDENCIES = ["esp32", "wifi"]

PurisFan = cg.esphome_ns.namespace("puris_p10").class_("PurisFan", cg.Component, fan.Fan)

CONFIG_SCHEMA = fan.fan_schema(PurisFan, default_restore_mode="NO_RESTORE").extend({
    cv.Required("air_level"): sensor.sensor_schema(accuracy_decimals=0),
    cv.Required("air_raw"): sensor.sensor_schema(
        accuracy_decimals=0, entity_category="diagnostic"
    ),
}).extend(cv.COMPONENT_SCHEMA)


async def to_code(config):
    var = await fan.new_fan(config)
    await cg.register_component(var, config)
    level = await sensor.new_sensor(config["air_level"])
    raw = await sensor.new_sensor(config["air_raw"])
    cg.add(var.set_air_sensors(level, raw))

"""One UART owner for metering and current capture on the PM Mini Gen3."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, sensor, uart
from esphome.const import CONF_ID

DEPENDENCIES = ["esp32", "uart"]
AUTO_LOAD = ["sensor", "binary_sensor"]
Meter = cg.esphome_ns.namespace("energy_meter").class_("Meter", cg.Component, uart.UARTDevice)
CHANNELS = {
    "voltage": ("V", 2, "voltage"),
    "current": ("A", 4, "current"),
    "power": ("W", 2, "power"),
    "apparent": ("VA", 2, "apparent_power"),
    "factor": ("%", 1, "power_factor"),
    "frequency": ("Hz", 2, "frequency"),
    "energy": ("kWh", 6, "energy"),
    "fast_peak": ("raw", 0, None),
    "wave_peak": ("raw", 0, None),
    "fast_rate": ("Hz", 1, None),
    "wave_rate": ("Hz", 1, None),
    "uart_errors": ("", 0, None),
    "discontinuities": ("", 0, None),
}
FLAGS = ("ready", "armed", "available")


def schema(key, unit, digits, kind):
    options = dict(unit_of_measurement=unit, accuracy_decimals=digits)
    if kind:
        options["device_class"] = kind
        options["state_class"] = "total_increasing" if key == "energy" else "measurement"
    else:
        options["entity_category"] = "diagnostic"
    return sensor.sensor_schema(**options)


CONFIG_SCHEMA = cv.Schema({
    cv.GenerateID(): cv.declare_id(Meter),
    cv.Optional("voltage_reference", default=15883.34116): cv.float_range(min=1, max=1e6),
    cv.Optional("current_reference", default=251065.6814): cv.float_range(min=1, max=1e7),
    **{cv.Required(k): schema(k, *spec) for k, spec in CHANNELS.items()},
    **{cv.Required(k): binary_sensor.binary_sensor_schema() for k in FLAGS},
}).extend(cv.COMPONENT_SCHEMA).extend(uart.UART_DEVICE_SCHEMA)

FINAL_VALIDATE_SCHEMA = uart.final_validate_device_schema(
    "energy_meter", baud_rate=9600, require_rx=True, require_tx=True,
    data_bits=8, parity="NONE", stop_bits=1)


async def to_code(config):
    var = await uart.new_uart_component(config)
    for k in CHANNELS:
        cg.add(getattr(var, "set_" + k)(await sensor.new_sensor(config[k])))
    for k in FLAGS:
        cg.add(getattr(var, "set_" + k)(await binary_sensor.new_binary_sensor(config[k])))
    cg.add(var.set_references(config["voltage_reference"], config["current_reference"]))

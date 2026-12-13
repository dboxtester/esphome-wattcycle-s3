import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import ble_client, binary_sensor, sensor, text_sensor
from esphome.const import STATE_CLASS_MEASUREMENT, STATE_CLASS_TOTAL_INCREASING

DEPENDENCIES = ["ble_client"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]

wattcycle_ns = cg.esphome_ns.namespace("wattcycle_ble")
WattcycleBLE = wattcycle_ns.class_("WattcycleBLE", cg.Component, ble_client.BLEClientNode)

CONF_NAME = "name"
CONF_UPDATE_INTERVAL = "update_interval"
CONF_INITIAL_DELAY = "initial_delay"

def make_sensor(unit=None, decimals=1, device_class=None, category=None, state_class=STATE_CLASS_MEASUREMENT):
    options = {"accuracy_decimals": decimals}
    if state_class is not None:
        options["state_class"] = state_class
    if unit is not None:
        options["unit_of_measurement"] = unit
    if device_class is not None:
        options["device_class"] = device_class
    if category is not None:
        options["entity_category"] = category
    return sensor.sensor_schema(**options)

SENSOR_CONFIG = {
    "voltage": make_sensor("V", 2, "voltage"),
    "current": make_sensor("A", 2, "current"),
    "power": make_sensor("W", 1, "power"),
    "battery_level": make_sensor("%", 0, "battery"),
    "cycles": make_sensor(None, 0, state_class=STATE_CLASS_TOTAL_INCREASING),
    "nominal_capacity": make_sensor("Ah", 1),
    "cycle_charge": make_sensor("Ah", 1),
    "battery_health": make_sensor(None, 0, category="diagnostic", state_class=None),
    "cell_delta": make_sensor("mV", 1),
    "problem_code": make_sensor(None, 0, category="diagnostic", state_class=None),
}

for i in range(1, 5):
    SENSOR_CONFIG[f"cell_voltage_{i}"] = make_sensor("V", 3, "voltage")
    SENSOR_CONFIG[f"temperature_{i}"] = make_sensor("°C", 1, "temperature")

BATTERY_SCHEMA = (
    cv.Schema({
        cv.GenerateID(): cv.declare_id(WattcycleBLE),
        cv.Required(CONF_NAME): cv.string,
        cv.Optional(CONF_UPDATE_INTERVAL, default="30s"): cv.positive_time_period_milliseconds,
        cv.Optional(CONF_INITIAL_DELAY, default="0s"): cv.positive_time_period_milliseconds,
        **{cv.Optional(key): schema for key, schema in SENSOR_CONFIG.items()},
        cv.Optional("problem_text"): text_sensor.text_sensor_schema(icon="mdi:alert-circle-check-outline"),
        cv.Optional("charge_mosfet"): binary_sensor.binary_sensor_schema(entity_category="diagnostic"),
        cv.Optional("discharge_mosfet"): binary_sensor.binary_sensor_schema(entity_category="diagnostic"),
    })
    .extend(ble_client.BLE_CLIENT_SCHEMA)
    .extend(cv.COMPONENT_SCHEMA)
)

CONFIG_SCHEMA = cv.ensure_list(BATTERY_SCHEMA)

async def to_code(config):
    for battery in config:
        var = await ble_client.new_ble_node_component(battery)
        cg.add(var.set_device_name(battery[CONF_NAME]))
        cg.add(var.set_update_interval(battery[CONF_UPDATE_INTERVAL].total_milliseconds))
        cg.add(var.set_initial_delay(battery[CONF_INITIAL_DELAY].total_milliseconds))
        for key in SENSOR_CONFIG:
            if key in battery:
                sens = await sensor.new_sensor(battery[key])
                cg.add(getattr(var, f"set_{key}_sensor")(sens))
        if "problem_text" in battery:
            sens = await text_sensor.new_text_sensor(battery["problem_text"])
            cg.add(var.set_problem_text_sensor(sens))
        if "charge_mosfet" in battery:
            sens = await binary_sensor.new_binary_sensor(battery["charge_mosfet"])
            cg.add(var.set_charge_mosfet_binary_sensor(sens))
        if "discharge_mosfet" in battery:
            sens = await binary_sensor.new_binary_sensor(battery["discharge_mosfet"])
            cg.add(var.set_discharge_mosfet_binary_sensor(sens))

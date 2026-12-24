import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import ble_client, esp32_ble_tracker
from esphome.const import CONF_ID

DEPENDENCIES = ["ble_client", "esp32_ble_tracker"]
CODEOWNERS = ["@denislooby"]
AUTO_LOAD = ["sensor", "text_sensor", "button"]

CONF_MAGNUS_HAWKI_ID = "magnus_hawki_id"
CONF_TANK_SHAPE = "tank_shape"
CONF_TANK_HEIGHT = "tank_height"
CONF_TANK_DIAMETER = "tank_diameter"
CONF_TANK_LENGTH = "tank_length"
CONF_TANK_WIDTH = "tank_width"
CONF_TANK_DEPTH = "tank_depth"
CONF_TANK_ENDS = "tank_ends"
CONF_END_DEPTH = "end_depth"
CONF_OFFSET = "offset"

# Must match the TankShape enum order in tank_math.h.
SHAPE_IDS = {
    "linear": 0,
    "horizontal_cylinder": 1,
    "vertical_cylinder": 2,
    "rectangular": 3,
}

magnus_hawki_ns = cg.esphome_ns.namespace("magnus_hawki")
MagnusHawki = magnus_hawki_ns.class_(
    "MagnusHawki",
    cg.PollingComponent,
    ble_client.BLEClientNode,
    esp32_ble_tracker.ESPBTDeviceListener,
)


def _validate_tank(config):
    shape = config.get(CONF_TANK_SHAPE)
    if shape is None:
        # Legacy configs set only tank_height -> linear. Any diameter
        # implies a horizontal cylinder (the common oil-tank case).
        shape = "horizontal_cylinder" if CONF_TANK_DIAMETER in config else "linear"
        config[CONF_TANK_SHAPE] = shape

    if shape == "horizontal_cylinder":
        if CONF_TANK_DIAMETER not in config:
            raise cv.Invalid("tank_diameter is required for tank_shape: horizontal_cylinder")
        if config.get(CONF_TANK_ENDS, "flat") == "dished":
            if CONF_END_DEPTH not in config or config[CONF_END_DEPTH] <= 0:
                raise cv.Invalid("end_depth (> 0, mm) is required when tank_ends: dished")
            if CONF_TANK_LENGTH not in config:
                raise cv.Invalid("tank_length is required when tank_ends: dished (level % depends on it)")
            if 2 * config[CONF_END_DEPTH] >= config[CONF_TANK_LENGTH]:
                raise cv.Invalid("2 * end_depth must be less than tank_length")
            if config[CONF_END_DEPTH] >= config[CONF_TANK_DIAMETER]:
                raise cv.Invalid("end_depth must be less than tank_diameter")
    elif shape == "vertical_cylinder":
        if CONF_TANK_DIAMETER not in config:
            raise cv.Invalid("tank_diameter is required for tank_shape: vertical_cylinder")
        if CONF_TANK_HEIGHT not in config:
            raise cv.Invalid("tank_height is required for tank_shape: vertical_cylinder")
    elif shape == "rectangular":
        for key in (CONF_TANK_WIDTH, CONF_TANK_DEPTH, CONF_TANK_HEIGHT):
            if key not in config:
                raise cv.Invalid(f"{key} is required for tank_shape: rectangular")
    elif shape == "linear":
        if CONF_TANK_HEIGHT not in config:
            raise cv.Invalid(
                "tank_height is required (or set tank_diameter for a cylinder)"
            )
    return config


CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(MagnusHawki),
            cv.Optional(CONF_TANK_SHAPE): cv.one_of(*SHAPE_IDS, lower=True),
            cv.Optional(CONF_TANK_HEIGHT): cv.positive_float,
            cv.Optional(CONF_TANK_DIAMETER): cv.positive_float,
            cv.Optional(CONF_TANK_LENGTH): cv.positive_float,
            cv.Optional(CONF_TANK_WIDTH): cv.positive_float,
            cv.Optional(CONF_TANK_DEPTH): cv.positive_float,
            cv.Optional(CONF_TANK_ENDS, default="flat"): cv.one_of(
                "flat", "dished", lower=True
            ),
            cv.Optional(CONF_END_DEPTH): cv.positive_float,
            cv.Optional(CONF_OFFSET, default=0): cv.float_,
        }
    )
    .extend(cv.polling_component_schema("14400s"))
    .extend(ble_client.BLE_CLIENT_SCHEMA)
    .extend(esp32_ble_tracker.ESP_BLE_DEVICE_SCHEMA),
    _validate_tank,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await ble_client.register_ble_node(var, config)
    await esp32_ble_tracker.register_ble_device(var, config)

    cg.add(var.set_tank_shape(SHAPE_IDS[config[CONF_TANK_SHAPE]]))
    cg.add(var.set_offset(config[CONF_OFFSET]))
    cg.add(var.set_tank_dished(config[CONF_TANK_ENDS] == "dished"))

    if CONF_TANK_HEIGHT in config:
        cg.add(var.set_tank_height(config[CONF_TANK_HEIGHT]))
    if CONF_TANK_DIAMETER in config:
        cg.add(var.set_tank_diameter(config[CONF_TANK_DIAMETER]))
    if CONF_TANK_LENGTH in config:
        cg.add(var.set_tank_length(config[CONF_TANK_LENGTH]))
    if CONF_TANK_WIDTH in config:
        cg.add(var.set_tank_width(config[CONF_TANK_WIDTH]))
    if CONF_TANK_DEPTH in config:
        cg.add(var.set_tank_depth(config[CONF_TANK_DEPTH]))
    if CONF_END_DEPTH in config:
        cg.add(var.set_end_depth(config[CONF_END_DEPTH]))

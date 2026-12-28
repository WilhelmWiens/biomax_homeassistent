import esphome.codegen as cg
from esphome.components import binary_sensor, button, number, sensor, switch, text_sensor, uart
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    CONF_INITIAL_VALUE,
    CONF_MAX_VALUE,
    CONF_MIN_VALUE,
    CONF_STEP,
    DEVICE_CLASS_CONNECTIVITY,
    DEVICE_CLASS_PROBLEM,
    DEVICE_CLASS_TEMPERATURE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_CELSIUS,
)

DOMAIN = "biomax"
DEPENDENCIES = ["uart"]
AUTO_LOAD = ["json", "sensor", "binary_sensor", "text_sensor", "number", "switch", "button"]

CONF_LINK = "link"
LINK_IO_BOX = "io_box"
LINK_WIFI_MODULE = "wifi_module"
# Entities that only exist when the ESP replaces the whole IO box (binary RS-485 frames).
IO_BOX_ONLY = ("relay_output", "triac_output", "simulated_temperature", "simulated_input")
CONF_PARAMETER = "parameter"
CONF_SETTINGS = "settings"
CONF_STATUS_INTERVAL = "status_interval"
CONF_SCALE = "scale"
CONF_SIMULATED_TEMPERATURE = "simulated_temperature"
CONF_SIMULATED_INPUT = "simulated_input"

biomax_ns = cg.esphome_ns.namespace("biomax")
BioMax = biomax_ns.class_("BioMax", cg.Component, uart.UARTDevice)
SimulatedTemperature = biomax_ns.class_("SimulatedTemperature", number.Number, cg.Parented.template(BioMax))
SimulatedInput = biomax_ns.class_("SimulatedInput", switch.Switch, cg.Parented.template(BioMax))
CommandButton = biomax_ns.class_("CommandButton", button.Button, cg.Parented.template(BioMax))
Command = cg.global_ns.namespace("biomax_protocol").enum("Command", is_class=True)
Setting = biomax_ns.class_("Setting", number.Number, cg.Parented.template(BioMax))

SENSORS = (
    "boiler_state",
    "boiler_temperature",
    "flue_temperature",
    "hotwater_temperature",
    "flame",
    "performance",
    "alarm",
    "silo",
    "ignitions",
    "fan_speed",
    "fan_output",
    "language",
    "thermal_switch",
    "ash_endstop",
    "external_input",
    "fuse_status",
    "auger",
    "igniter",
)

# Read-only controller settings, reported as cfg_data_1 ids 41 to 44 (id 38 is the software version).
REPORT_SENSORS = {
    "hardware_version": 41,
    "fan_rpm_low": 42,
    "fan_rpm_high": 43,
    "min_performance": 44,
}

# Settings 35..37 are floats, these are 16 bit, all others 8 bit (controller firmware).
FLOAT_PARAMETERS = (35, 36, 37)
U16_PARAMETERS = (1, 2, 4, 7, 8, 9, 10, 14, 17)

BINARY_SENSORS = {
    "relay_output": "set_relay_output_binary_sensor",
    "triac_output": "set_triac_output_binary_sensor",
    "controller_online": "set_controller_online_binary_sensor",
    "alarm_active": "set_alarm_active_binary_sensor",
}

COUNTERS = {
    "rx_frames": "set_rx_frames_sensor",
    "tx_frames": "set_tx_frames_sensor",
    "rx_errors": "set_rx_errors_sensor",
    "rx_bytes": "set_rx_bytes_sensor",
    "tx_bytes": "set_tx_bytes_sensor",
}

TEXT_SENSORS = {
    "last_request": "set_last_request_text_sensor",
    "last_reply": "set_last_reply_text_sensor",
    "software_version": "set_software_version_text_sensor",
}

STATE_TEXT_SENSORS = {
    "alarm_text": "set_alarm_text_text_sensor",
    "boiler_state_text": "set_boiler_state_text_text_sensor",
    "last_command": "set_last_command_text_sensor",
}

BUTTONS = {
    "start_button": Command.START,
    "stop_button": Command.STOP,
    "reset_alarm_button": Command.RESET_ALARM,
}


def _validate_settings(settings):
    seen = set()
    for setting in settings:
        parameter = setting[CONF_PARAMETER]
        if parameter in seen:
            raise cv.Invalid(f"Setting parameter {parameter} is configured twice")
        seen.add(parameter)
        scale = setting[CONF_SCALE]
        low, high = setting[CONF_MIN_VALUE] / scale, setting[CONF_MAX_VALUE] / scale
        if low >= high:
            raise cv.Invalid(f"Setting {parameter}: min_value must be below max_value")
        if parameter not in FLOAT_PARAMETERS:
            limit = 65535 if parameter in U16_PARAMETERS else 255
            if low < 0 or high > limit:
                raise cv.Invalid(f"Setting {parameter} is stored as an integer, allowed range is 0 to {limit}")
    return settings


def _validate_link(config):
    if config[CONF_LINK] == LINK_WIFI_MODULE:
        for name in IO_BOX_ONLY:
            if name in config:
                raise cv.Invalid(
                    f"'{name}' is not available with link: {LINK_WIFI_MODULE}; "
                    "the IO box CPU handles its outputs and inputs itself"
                )
    return config


SETTING_SCHEMA = number.number_schema(Setting).extend(
    {
        cv.Required(CONF_PARAMETER): cv.int_range(min=0, max=37),
        cv.Required(CONF_MIN_VALUE): cv.float_,
        cv.Required(CONF_MAX_VALUE): cv.float_,
        cv.Optional(CONF_STEP, default=1): cv.positive_float,
        cv.Optional(CONF_SCALE, default=1.0): cv.positive_float,
    }
)

COUNTER_SCHEMA = sensor.sensor_schema(
    accuracy_decimals=0,
    state_class=STATE_CLASS_TOTAL_INCREASING,
    entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(BioMax),
            cv.Optional(CONF_LINK, default=LINK_IO_BOX): cv.one_of(LINK_IO_BOX, LINK_WIFI_MODULE, lower=True),
            cv.Optional(CONF_STATUS_INTERVAL, default="10s"): cv.All(
                cv.positive_time_period_seconds,
                cv.Range(min=cv.TimePeriod(seconds=1), max=cv.TimePeriod(minutes=5)),
            ),
            **{cv.Optional(name): sensor.sensor_schema() for name in SENSORS},
            **{cv.Optional(name): sensor.sensor_schema() for name in REPORT_SENSORS},
            cv.Optional("relay_output"): binary_sensor.binary_sensor_schema(),
            cv.Optional("triac_output"): binary_sensor.binary_sensor_schema(),
            cv.Optional("controller_online"): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_CONNECTIVITY,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional("alarm_active"): binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PROBLEM),
            **{cv.Optional(name): text_sensor.text_sensor_schema() for name in STATE_TEXT_SENSORS},
            **{cv.Optional(name): button.button_schema(CommandButton) for name in BUTTONS},
            **{cv.Optional(name): COUNTER_SCHEMA for name in COUNTERS},
            **{
                cv.Optional(name): text_sensor.text_sensor_schema(entity_category=ENTITY_CATEGORY_DIAGNOSTIC)
                for name in TEXT_SENSORS
            },
            cv.Optional(CONF_SIMULATED_TEMPERATURE): number.number_schema(
                SimulatedTemperature,
                unit_of_measurement=UNIT_CELSIUS,
                device_class=DEVICE_CLASS_TEMPERATURE,
            ).extend(
                {
                    cv.Optional(CONF_INITIAL_VALUE, default=20.0): cv.float_,
                    cv.Optional(CONF_MIN_VALUE, default=-40.0): cv.float_,
                    cv.Optional(CONF_MAX_VALUE, default=120.0): cv.float_,
                    cv.Optional(CONF_STEP, default=0.1): cv.positive_float,
                }
            ),
            cv.Optional(CONF_SIMULATED_INPUT): switch.switch_schema(SimulatedInput),
            cv.Optional(CONF_SETTINGS): cv.All(cv.ensure_list(SETTING_SCHEMA), _validate_settings),
        }
    )
    .extend(cv.COMPONENT_SCHEMA)
    .extend(uart.UART_DEVICE_SCHEMA),
    _validate_link,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)
    cg.add(var.set_status_interval(config[CONF_STATUS_INTERVAL].total_seconds))
    cg.add(var.set_wifi_module_link(config[CONF_LINK] == LINK_WIFI_MODULE))

    for name in SENSORS:
        if name in config:
            entity = await sensor.new_sensor(config[name])
            cg.add(getattr(var, f"set_{name}_sensor")(entity))

    for name, parameter in REPORT_SENSORS.items():
        if name in config:
            entity = await sensor.new_sensor(config[name])
            cg.add(var.set_report_sensor(parameter, entity))

    for name, setter in BINARY_SENSORS.items():
        if name in config:
            entity = await binary_sensor.new_binary_sensor(config[name])
            cg.add(getattr(var, setter)(entity))

    for name, setter in COUNTERS.items():
        if name in config:
            entity = await sensor.new_sensor(config[name])
            cg.add(getattr(var, setter)(entity))

    for name, setter in {**TEXT_SENSORS, **STATE_TEXT_SENSORS}.items():
        if name in config:
            entity = await text_sensor.new_text_sensor(config[name])
            cg.add(getattr(var, setter)(entity))

    for name, command in BUTTONS.items():
        if name in config:
            entity = await button.new_button(config[name])
            await cg.register_parented(entity, var)
            cg.add(entity.set_command(command))

    if CONF_SIMULATED_TEMPERATURE in config:
        conf = config[CONF_SIMULATED_TEMPERATURE]
        entity = await number.new_number(
            conf,
            min_value=conf[CONF_MIN_VALUE],
            max_value=conf[CONF_MAX_VALUE],
            step=conf[CONF_STEP],
        )
        await cg.register_parented(entity, var)
        cg.add(var.set_simulated_temperature_number(entity, conf[CONF_INITIAL_VALUE]))

    if CONF_SIMULATED_INPUT in config:
        entity = await switch.new_switch(config[CONF_SIMULATED_INPUT])
        await cg.register_parented(entity, var)
        cg.add(var.set_simulated_input_switch(entity))

    for conf in config.get(CONF_SETTINGS, []):
        entity = await number.new_number(
            conf,
            min_value=conf[CONF_MIN_VALUE],
            max_value=conf[CONF_MAX_VALUE],
            step=conf[CONF_STEP],
        )
        await cg.register_parented(entity, var)
        cg.add(entity.set_parameter(conf[CONF_PARAMETER]))
        cg.add(entity.set_scale(conf[CONF_SCALE]))
        cg.add(var.add_setting(entity))

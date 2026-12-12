# BioMax ESPHome Monitor

Monitor and control a BioMax pellet stove from Home Assistant over its RS-485 IO-box
port. Tested on a real BioMax stove with an ESP32-C3; the ESP32-C6 build compiles but is untested.

The ESP **replaces the BioMax IO box**. It answers the controller's polls, so the stove
sees an IO box, and Home Assistant gets everything the controller reports.

- **Stove data**: boiler/flue/hot-water temperature, flame light, burner output, fan, silo content, ignitions, state and alarm code.
- **IO box outputs**: the relay and triac states the controller commands.
- **IO box inputs (simulated)**: a hot-water temperature and an external start/stop contact that you set from Home Assistant.
- **Settings**: read and change the controller's settings (boiler setpoint, fuel rate, air cleaning, hot water, ...).
- **Diagnostics**: packets received/sent, invalid packets, bytes, controller online, last request and reply.

**Remove the original IO box before connecting the ESP.** Two devices answering the same
poll corrupt the bus. Keep the IO box so you can restore the original setup.

## Install

### 1. Parts

- ESP32-C3 or ESP32-C6 board (for example Seeed XIAO)
- 3.3 V RS-485 transceiver (for example SN65HVD75)
- Home Assistant and ESPHome (dashboard or command line)

### 2. Wire it

The ESP talks RS-485 (57600 baud, 8N1, half duplex) through the transceiver to the
controller's IO-box jack.

| Signal | ESP32-C3 (XIAO) | ESP32-C6 (XIAO) | Transceiver |
|---|---|---|---|
| UART RX | GPIO20 (D7) | GPIO17 | RO / R |
| UART TX | GPIO21 (D6) | GPIO18 | DI / D |
| Direction | GPIO4 | GPIO16 | DE and /RE tied together |
| Ground | GND | GND | GND |
| Supply | 3V3 | 3V3 | VCC |

The ESPHome `flow_control_pin` switches the direction pin automatically.

Controller jack, pin numbers as measured on the IO-box side of the cable (check the
numbering and your cable before connecting):

| RJ45 pin | Signal |
|---|---|
| 1 | RS-485 B |
| 2 | RS-485 A |
| 3, 6 | Ground |
| 7, 8 | Supply, 12-18 V |
| 4, 5 | Unused / unknown |

Match A and B to your transceiver. If "Packets received from BioMax" stays at 0 while the
controller is on, swap A and B; this is harmless on RS-485.

**Power:** the jack supply is too high for the ESP and the transceiver; use a regulator
rated for its whole range. Its current capacity has not been established, so power the ESP
from USB or a separate supply unless you have verified it. Never feed the jack supply or
5 V into a GPIO.

On the XIAO ESP32-C6, GPIO3 and GPIO14 control the onboard antenna switch and must not be
used for the interface; the C6 configuration sets both low at boot.

**Safety:** the controller and IO box are connected to mains-powered equipment. Switch the
boiler off before changing the wiring, and do not open or modify mains equipment unless you
are qualified. Do not bypass the boiler's safety thermostat, thermal fuse or protective earth.

### 3. Deploy the firmware

Copy `esphome/biomax-c3.yaml` (or `biomax.yaml` for the C6), `esphome/packages/` and
`esphome/components/` into your ESPHome config folder, add the secrets from
`esphome/secrets.example.yaml` to its `secrets.yaml`, and install from the dashboard or with
`esphome run biomax-c3.yaml`.

If ESPHome runs on another machine, `./deploy.sh user@host:/path/to/esphome/config` copies
the files with `scp` and deletes nothing there.

### 4. Add to Home Assistant

The device appears in **Settings → Devices & Services → ESPHome**.

## Entities

| Entity | Purpose |
|---|---|
| Boiler/flue/hot-water temperature, flame light, burner output, fan speed/output, silo content, ignition count, boiler state, alarm code, external input, fuse status, auger, igniter, minimum burner output | Stove data reported by the controller. Language, thermal switch, ash end switch, hardware version, fan speed limits and the "IO box hot-water temperature" sensor are disabled by default |
| IO box relay, IO box triac | Outputs the controller switches (read only) |
| Simulated hot-water temperature | Temperature the controller reads from the IO box sensor input (survives reboot). Enable "IO box hot-water temperature" to see it come back through the controller |
| Simulated external input | On = the external start/stop contact is closed |
| All 38 controller settings | Numbers you can read and change (see Settings) |
| Controller online, Packets received from BioMax, Packets sent to BioMax, Invalid packets received, Last request from BioMax, Last reply to BioMax | Diagnostics |

Stove data is refreshed every 10 seconds (`status_interval` in `esphome/packages/biomax-common.yaml`,
1 s to 5 min). The controller itself reports only every 5 minutes, so right after the ESP starts
the first values can take up to 5 minutes; settings appear within seconds.

## Settings

All 38 settings the controller accepts (boiler, fuel, air cleaning, ash, hot water, ignition,
fan curve, PID, ...) are numbers in Home Assistant. Settings meant for commissioning or
calibration (ignition, fan curve, auger dose, PID, boiler type, boost times) are disabled by
default; enable them under the device in Home Assistant.

A changed setting is sent to the controller with its next status report and confirmed when the
controller reports the new value back (the number then shows the controller's value). The
controller appears to keep values set this way in memory only: they are lost when it restarts,
until a setting is saved on its touchscreen.

The ranges are conservative limits chosen here, not limits from the controller, which does no
range checking on these values: a wrong value reaches the burner control.

## Customize

Edit `esphome/packages/biomax-common.yaml` to rename entities, disable unused ones
(`disabled_by_default: true`) or change units and precision. A setting entry looks like this:

```yaml
biomax:
  settings:
    - parameter: 6          # controller setting number (0-37)
      name: Minimum operation pause
      min_value: 1
      max_value: 8
      unit_of_measurement: h
```

`scale` converts between the controller's unit and the shown unit (shown = controller value x
scale), for example `scale: 20` for a value the controller counts in 20 ms steps. Values are
rounded up to the next controller step. Parameters 1, 2, 4, 7, 8, 9, 10, 14 and 17 are 16 bit,
35 to 37 are floating point (PID gains) and all others are 8 bit; the range is checked when the
config is validated.

## How it works

The component (`esphome/components/biomax/`) has three parts: `protocol.h` (framing: 7E
delimiters, byte stuffing, CRC-16/CCITT-FALSE), `iobox.h` (the emulation, independent of
ESPHome) and `biomax.h/.cpp` (UART, entities, publishing).

- **Replies.** The controller accepts any CRC-valid frame as the reply; the address is not
  checked and the ESP uses `0x10`. Reply flags are `0x40` plus bit 5 mirrored from the request;
  bit 4 stays 0 (bit 4 = 1 on a poll means "no data" and aborts the exchange).
- **Polls.** id 0 (temperature) is answered with a big-endian float, id 1 (contact) with a value
  whose bit 0 is 1 while the contact is open, id 2 (outputs) and id 4 (init) are echoed.
- **Wi-Fi/cloud channel (id 3).** The controller sends JSON and polls for the answer, which must
  contain the number of `0x04`-terminated messages it waits for:

| Controller sends | Answer (messages) |
|---|---|
| `devicedrive` `status` | link status `GOT_IP` (1) |
| `setup` with network settings, `visibility:-1`, `introspect` | `{"devicedrive":{"result":"OK"}}` (1) |
| `setup` with `visibility:0` or `silent_connect` | result OK, then link status (2) |
| `status_info`, `cfg_data_1` report, `cfg_req`, `ConnectCode` | `{"response":"OK","cfg_data":false}` (1) |

  The answer to `status_info` must contain `cfg_data`, `cfg_data_1`, `cfg_chg` or `service`;
  otherwise the controller restarts its Wi-Fi handshake after 150 s.
- **Reading settings.** `{"response":"OK","cfg_data":true}` makes the controller send all its
  settings (a `cfg_data_1` report) about 2.5 s later. The ESP asks for this after it starts and
  after every controller handshake, and again after 60 s without a report.
- **Writing settings.** `{"response":"OK","cfg_data_1":{"000":65,"035":5.5}}` writes settings
  (ids 0 to 37). The controller applies them and sends a report, which the ESP uses as
  confirmation; unconfirmed settings are resent up to 3 times.
- **Report interval.** The controller sends `status_info` every 300000 ms by default.
  `{"service":{"interval":10}}` in an answer sets it in seconds; the ESP sends this once after
  start and after every controller handshake.

## Troubleshooting

**Everything shows "unknown"**
1. Check "Controller online" and "Packets received from BioMax". If both are zero, check the wiring (A/B, direction pin, ground).
2. Make sure the controller has the IO box option enabled and the real IO box is disconnected.
3. "Invalid packets received" counting up means wrong polarity or noise.
4. Check "Last request from BioMax" / "Last reply to BioMax" and the ESPHome logs.
5. Stove data (not settings) can take up to 5 minutes after the ESP starts.

**Packets received, none sent:** the controller is polling but the ESP does not answer. Check
the direction pin wiring and that `flow_control_pin` matches your board.

**Build fails:** make sure `biomax-c3.yaml`/`biomax.yaml`, `packages/` and `components/` are all
in the ESPHome config folder, and that `secrets.yaml` has `wifi_ssid`, `wifi_password` and
`biomax_api_key`.

## Development

Host tests for the framing and the emulation:

```bash
ARDUINOJSON_DIR=<ArduinoJson src dir> esphome/tests/run.sh
```

The ArduinoJson headers are in `<config>/.esphome/build/<device>/managed_components/bblanchon__arduinojson/src`
after any ESPHome build.

## License

As per original BioMax project.

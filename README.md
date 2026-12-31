# BioMax for Home Assistant (ESPHome)

Monitor and control a BioMax pellet stove from Home Assistant: read the stove data, see what the
controller switches, and change the controller's settings.

Builds:

- **BioMax IO Box**: an ESP32 replaces the IO box on the controller's RS-485 port. Tested on a
  real BioMax stove with an ESP32-C3; the ESP32-C6 build compiles but is untested.
- **BioMax Wi-Fi Module** (beta): ESPHome on the IO box's own Wi-Fi module, with the original IO
  box left in place. See [BioMax Wi-Fi Module build](#biomax-wi-fi-module-build-beta).

The rest of this README describes the IO Box build.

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

**A. From Home Assistant (recommended).** Nothing to copy; ESPHome downloads the component from
this repository (the latest release) and compiles it.

1. Open the ESPHome add-on (or dashboard) and create a new device, then choose to edit its YAML.
2. Replace the YAML with the contents of
   [`esphome/install/biomax-iobox-xiao-esp32c3.yaml`](esphome/install/biomax-iobox-xiao-esp32c3.yaml)
   (or the `esp32c6` file).
3. In **Secrets**, make sure `wifi_ssid`, `wifi_password`, `biomax_ap_password` and
   `biomax_api_key` exist (see
   [`esphome/secrets.example.yaml`](esphome/secrets.example.yaml)).
4. Install. The first install has to go over USB.

To update, click **Install** again: ESPHome always takes the latest release. If your YAML still has a
fixed version (`ref: v1.4.1`, `@v1.4.1`), change both to `main` and add `refresh: always` to both, as in
the install file. To stay on one version, use its tag in both places instead of `main`. Read the
[changelog](CHANGELOG.md) before updating.
Home Assistant can tell you when there is one, see [Update notification](#update-notification).

**B. Manual copy** (for heavy customization or other boards). Copy `esphome/biomax-iobox-c3.yaml`
(or `biomax-iobox-c6.yaml`), `esphome/packages/` and `esphome/components/` into your ESPHome config
folder, add the secrets from `esphome/secrets.example.yaml` to its `secrets.yaml`, and install
from the dashboard or with `esphome run biomax-iobox-c3.yaml`. For another board, copy one of the
`packages/board-*.yaml` files and change the pins.

If ESPHome runs on another machine, `./deploy.sh user@host:/path/to/esphome/config` copies
the files with `scp` and deletes nothing there.

### 4. Add to Home Assistant

The device appears in **Settings → Devices & Services → ESPHome**.

### Update notification

Home Assistant can check GitHub every 6 hours and show **BioMax firmware** under
**Settings → Updates** when a newer release is out. It needs firmware v1.5.0 or later on the device.

1. Copy [`home-assistant/biomax_update.yaml`](home-assistant/biomax_update.yaml) to
   `/config/packages/` (create the folder if needed).
2. Add this to `/config/configuration.yaml`; if there is already a `homeassistant:` section, add only
   the `packages:` line to it:

   ```yaml
   homeassistant:
     packages: !include_dir_named packages
   ```

3. Restart Home Assistant.

There is no Install button: the firmware contains your Wi-Fi password and keys, so ESPHome has to
build it. Click **Install** for the device in ESPHome; the notice disappears when the device is back.
Keep the entity ID of the "Firmware version" sensor as it is (`sensor.*biomax*_firmware_version`), or
change `installed_version` in the file to match.

### Wi-Fi name or password changed

When the device cannot reach your Wi-Fi, it opens its own access point, **BioMax Setup**. Join it
with the password from `biomax_ap_password`, open `http://192.168.4.1` if no page appears by
itself, and enter the new Wi-Fi. Also change `wifi_ssid` and `wifi_password` in your secrets, so
the next install has the new values.

The device keeps answering the controller while Wi-Fi or Home Assistant is away; it does not reboot.

## BioMax Wi-Fi Module build (beta)

**Status:** runs on a real IO box (2 MB WRF01-M24A) with a stove controller: stove data,
reading and changing settings, start and stop, and the "BioMax Setup" access point work. Restart
tests are still open, see [TODO.md](TODO.md). Feedback welcome.

The IO box carries a DeviceDrive **WRF01-M24A** Wi-Fi module, an ESP-WROOM-02 (ESP8266) with
DeviceDrive firmware. `esphome/biomax-wifi-wrf01.yaml` replaces that firmware with ESPHome. The IO box
stays installed: its STM32 keeps the relay, triac, hot-water sensor and contact, and tunnels
the controller's JSON (`status_info`, `cfg_data_1`, DeviceDrive `setup`/`status`) to the module.
The component answers like the module and the cloud (`link: wifi_module`), so no RS-485
transceiver is needed.

- The controller always gets the connection status `GOT_IP`, also while Wi-Fi is down, so that it
  keeps sending data. The IP address is the module's real one (`0.0.0.0` until it first connects).
- Not available in this mode: IO box relay/triac state, simulated temperature and contact.
- Build size: about 450 KB flash and 38 KB static RAM. The config targets 2 MB flash
  (`board: esp_wroom_02`); the build also fits a 1 MB module with OTA (`board: esp01_1m`).
- UART0 (GPIO1/GPIO3) goes to the STM32, so the log is on UART1, TX on **GPIO2** (unused pin).

Measured on the original firmware with a logic analyzer:

- UART0: TXD0 (GPIO1) to the STM32, RXD0 (GPIO3) from it, 115200 baud 8N1. GPIO13/15 are
  not used.
- The STM32 forwards the id3 JSON from the bus unchanged, ending in `0x04`. The module
  answers about 1 ms later in the same format. A message without `0x04` is processed after
  200 ms of silence.
- Flash: 2 MB (`esptool.py flash_id`: manufacturer a1, device 4015), QIO, 40 MHz. The
  original firmware's image header (and so the ROM boot log) says 8 Mbit (1 MB): it was built
  for 1 MB. Some module variants may really have 1 MB, so check `flash_id` before flashing and
  use `board: esp01_1m` on a 1 MB module.
- EN has a pull-down; the running STM32 drives it high. The id4 bus command pulls it low,
  which resets the module.
- The STM32 switches the module's supply: EN and RST dropped together for 17 ms, followed by a
  power-on boot (`rst cause:1`). What triggers this is unknown.
- Power-on sequence: RST and IO16 rise with the supply and stay high (IO16 is tied to RST or
  the supply, not a handshake line). EN follows 20 ms later and the ROM boot log starts after
  about 55 ms. With the original firmware, IO0 is high at boot and goes low about 200 ms after
  power-on, at the moment the module firmware starts, then stays low. The original module
  firmware drives it low, not the STM32: with ESPHome on the module, IO0 stays high while the
  STM32 runs. Nothing seen so far lets the STM32 start the module in the ROM bootloader.
- The STM32 sends the module nothing on its own (no setup or status queries at boot); it only
  forwards the controller's id3 messages. The module answers within 1 ms and is on Wi-Fi
  (`GOT_IP`) within 40 s of power-on.

### Install the Wi-Fi Module build

1. **Build in Home Assistant.** In the ESPHome add-on create a new device, replace its YAML with
   [`esphome/install/biomax-wifi-wrf01.yaml`](esphome/install/biomax-wifi-wrf01.yaml), and make
   sure **Secrets** has `wifi_ssid`, `wifi_password`, `biomax_ap_password` and `biomax_api_key`.
   Then **Install → Manual download** and save the firmware (`.bin`).
2. **First flash over serial** (the module has no OTA yet). You need a 3.3 V USB-serial adapter
   and access to the module's pins and the STM32's NRST (see "Before the first flash" below):
   `esptool.py --port <port> write_flash 0x0 <firmware>.bin`.
3. **Add to Home Assistant.** Power the IO box normally. The device appears under
   **Settings → Devices & services** as discovered "BioMax Wi-Fi Module"; add it and enter the
   `biomax_api_key` when asked.
4. **Updates** go over Wi-Fi: click **Install** in the ESPHome add-on; it takes the latest release.

To go back, write your backup with `esptool.py write_flash 0x0 wrf01-backup.bin`.

### Before the first flash

1. Check the flash size with `esptool.py flash_id` (2 MB or 1 MB, see above) and back up the
   original firmware: `esptool.py read_flash 0 ALL wrf01-backup.bin`. Keep the backup private:
   its settings sectors (0xFB000–0xFFFFF on 2 MB) hold the Wi-Fi SSID and password.
2. Hold the STM32 in reset (NRST low) or take the module out while flashing, so it cannot
   reset the module halfway. With the STM32 in reset nothing holds EN up, so drive EN high
   yourself; IO0 low at reset selects the ROM bootloader as usual.

## Entities

| Entity | Purpose |
|---|---|
| Boiler/flue/hot-water temperature, flame light, burner output, fan speed/output, silo content, ignition count, boiler state, alarm code, external input, fuse status, auger, igniter | Stove data reported by the controller. Language, thermal switch, ash end switch, hardware version and the "IO box hot-water temperature" sensor are disabled by default |
| Boiler state, Alarm, Alarm active | Readable state and alarm; use "Alarm active" for notifications (see [Alarms](#alarms)) |
| Start, Stop, Reset alarm, Last command | Remote control; Start is disabled by default (see [Remote control](#remote-control)) |
| IO box relay, IO box triac | Outputs the controller switches (read only) |
| Simulated hot-water temperature | Temperature the controller reads from the IO box sensor input (survives reboot). Enable "IO box hot-water temperature" to see it come back through the controller |
| Simulated external input | On = the external start/stop contact is closed |
| All 38 controller settings | Numbers you can read and change (see Settings) |
| Controller online, Packets received from BioMax, Packets sent to BioMax, Invalid packets received, Last request from BioMax, Last reply to BioMax, Controller software version, Firmware version (of this device) | Diagnostics |

Stove data is refreshed every 10 seconds (`status_interval` in `esphome/packages/biomax-common.yaml`,
1 s to 5 min). The controller itself reports only every 5 minutes, so right after the ESP starts
the first values can take up to 5 minutes; settings appear within seconds.

## Alarms

The texts come from the controller firmware. The checks are hints; the BioMax manual takes priority.
Switch off the mains before opening the controller or the IO box.

| Code | Alarm | What to check | Remote reset |
|---|---|---|---|
| 1 | Overheating | Let the boiler cool; pump and water flow | no |
| 2 | Burner disconnected or pellet shaft hot | Thermal fuse on the drop tube, burn-back | no |
| 4 | Start-up failed or no fuel | Pellets, igniter, burner | once, until the stove has burned again |
| 5 | No fuel | Silo, auger, flame sensor | yes |
| 6 | Ash plate fault | The ash plate did not reach its switch; look for a blockage | yes |
| 7 / 8 | Boiler temperature sensor missing / defective | Sensor and cable | yes |
| 9 / 10 | Flue temperature sensor missing / defective | Sensor and cable | yes |
| 12 | Flue fan fault | Fan; the over-boil safety thermostat may have cut it off | yes |
| 13 | Controller fuse blown | Fuse next to the transformer on the controller board (reported from hardware version 3) | yes |
| 14 | Auger calibration needed | Weigh the auger dose again | yes |
| 15 | IO box not responding | IO box power, its own fuse, the cable to the controller | yes |

Other codes show as "Unknown alarm (code)" and cannot be reset remotely. If the IO box or the Wi-Fi
module loses power, Home Assistant shows the device as unavailable instead of an alarm.

## Remote control

Start and Stop are tested on a real stove with the Wi-Fi Module build. **Reset alarm is not tested
yet.** The commands were worked out from the controller firmware (1.41).
**Start lights a real fire without anyone at the stove:** enable that button only if you accept that.

- **Start** works only when the stove is stopped and has no alarm. With external start/stop enabled
  and its contact open, the stove goes to "Waiting".
- **Stop** works while the stove is running or waiting. Hot-water priority or an enabled external
  contact can start the stove again by themselves in some states, as without this device.
- **Reset alarm** clears the alarm and never starts the stove. The alarm can return if the fault is
  still there. A failed start-up can be reset only once until the stove has burned again, because
  repeated attempts can pile up unburnt pellets. The limit survives a restart of the device.
- Each command is checked against the next stove report (about 10 s) and sent once, never repeated.
  It expires after 30 s without a report, so keep `status_interval` below 30 s.
- **Last command** shows whether the command was sent, confirmed or refused, and why.

These buttons do not replace the stove's own safety functions or its main switch.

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

### Fan curve card

A dashboard card that draws the fan curve and lets you edit it: drag a point (or use − / + and the
arrow keys) and the graph follows. Nothing is sent to the stove until you press **Apply**; the grey
line shows the current curve until then. The orange dot and
the dashed line show the fan output right now. The stove does not report its place on the curve, so the
dot sits where the curve first has that output, or at an end when the output is outside the curve.

1. Enable "Fan curve start" and "Fan curve point 1" to "11" on the device page in Home Assistant.
2. Copy [`home-assistant/biomax-fan-curve-card.js`](home-assistant/biomax-fan-curve-card.js) to
   `/config/www/` (create the folder if needed and restart Home Assistant once if it is new).
3. **Settings → Dashboards → ⋮ → Resources → Add resource**: URL `/local/biomax-fan-curve-card.js`,
   type *JavaScript module*. If you do not see Resources, turn on *Advanced mode* in your profile.
4. Reload the browser, edit a dashboard and add the card **BioMax fan curve**.

The card finds the entities by itself. Options, all optional:

```yaml
type: custom:biomax-fan-curve-card
title: Fan curve
prefix: biomax_io_box          # with more than one device: number.<prefix>_fan_curve_start
fan_output: sensor.my_fan      # if you renamed the fan output entity (%)
fan_speed: sensor.my_fan_rpm   # if you renamed the fan speed entity (rpm)
```

If you renamed the numbers, list all 12 under `entities:`, the start first, then points 1 to 11.
After replacing the file, change the resource URL to `...card.js?v=2` so browsers load the new one.
It is not known which burner output each point belongs to, so the axis shows the point numbers.

## Hidden service menu on the stove

The controller has a hidden service menu. It opens from the stove's touchscreen, not from Home
Assistant, and has no password. The steps come from the controller firmware (1.41 and 1.40.1) and
use on a real stove.

1. Wake the screen and go to the front screen with the picture of the boiler.
2. Tap the **black door (hatch) of the boiler** in the picture about **6 times**. The firmware counts
   5 taps; the first one may only wake the screen. Touching a menu button or the start/stop button in
   between starts the count again.
3. Leave the menu with its back button.

Other taps on the front screen:

| Tap | Effect |
|---|---|
| Clock, 3 to 4 times | Child lock (menu lock) on or off; a padlock shows |
| Auger pipe, 3 to 4 times | Key data screen |

The hidden menu contains:

- PID gains
- test menus that switch outputs directly (fan, ash plate, auger, igniter)
- **load the defaults of the boiler model**: overwrites your settings
- auger dose on-time, and the ignition and fan settings
- on the second page, top right, a **button without a label**: the minimum burner output in percent
  (10 to 100, factory default 18). It is the same value as "MIN. PERF." ("MIN YDELSE", "MIN. BETRIEB")
  in the normal menu, so use that one instead. The controller does not send this value over Wi-Fi

**Warning:** this menu is meant for service. The output tests can run the auger and the igniter by
hand, so use them only with the stove stopped and cold, and while you stand next to it. Note down or
photograph the current values before you change anything. Many of them are also available as
[settings](#settings) in Home Assistant.

## Customize

With the Home Assistant install (A) you can override single entities in your own YAML, for example:

```yaml
biomax:
  silo:
    name: Pellet silo
  rx_bytes:
    disabled_by_default: false
```

The `settings:` list is replaced as a whole when you set it, so for larger changes use the
manual copy (B) and edit `esphome/packages/biomax-common.yaml` to rename entities, disable unused ones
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
| `setup` with `visibility:0` | result OK, then link status (2) |
| `setup` with `silent_connect` (every 30 s) | result OK, then `{"configuration":{"mac":"..."},"device_state":{"rssi":"-61"}}` (2); the controller shows this signal strength, or -1000 without it |
| `status_info`, `cfg_data_1` report, `cfg_req`, `ConnectCode` | `{"response":"OK","cfg_data":false}` (1) |

  The answer to `status_info` must contain `cfg_data`, `cfg_data_1`, `cfg_chg` or `service`;
  otherwise the controller restarts its Wi-Fi handshake after 150 s.
- **Reading settings.** `{"response":"OK","cfg_data":true}` makes the controller send all its
  settings (a `cfg_data_1` report) about 2.5 s later. The ESP asks for this after it starts and
  after every controller handshake, and again after 60 s without a report.
- **Writing settings.** `{"response":"OK","cfg_data_1":{"000":65,"035":5.5}}` writes settings
  (ids 0 to 37). The controller applies them and sends a report, which the ESP uses as
  confirmation; unconfirmed settings are resent up to 3 times.
- **Remote control.** `{"response":"OK","service":{"run_mode":"start"}}` acts like the stove's
  start/stop button when the stove is stopped or in alarm, `"stop"` in every state except stopped. In
  alarm both only clear the alarm, so the ESP always resets an alarm with `"stop"`.
- **Report interval.** The controller sends `status_info` every 300000 ms by default.
  `{"service":{"interval":10}}` in an answer sets it in seconds; the ESP sends this once after
  start and after every controller handshake.

### Bus command map (reverse-engineered)

The full set of message ids the original IO box answers, worked out from a logic-analyzer
capture of the real IO box on the bus and cross-checked against a Ghidra disassembly of the
controller firmware (the controller's Wi-Fi/IO-box stack). The id, not the `cmd` byte, selects
the register; the controller ignores the `cmd` value on a read. "Emulated" marks what this
component implements.

| id | Direction | Payload | Meaning | Emulated |
|---|---|---|---|---|
| 0 | read (cmd 3) | big-endian float | hot-water (VVB) temperature from the IO box sensor | yes |
| 1 | read (cmd 1) | 4 bytes, bit 0 = 1 when open | external start/stop contact | yes |
| 2 | write (cmd 1) | bit 0 relay, bit 1 triac | outputs; the box echoes the value | yes |
| 3 | read/write (cmd 4) | JSON ending in `0x04` | DeviceDrive cloud channel | yes |
| 4 | write (any cmd/payload) | — | **resets the Wi-Fi module** (see below) | no (the ESP echoes it) |
| 5 | read | observed `0x000027d8` (10200) | STM32-internal register; the controller never polls it | yes (fixed captured value) |
| 6 | read | observed `0x00000001` | STM32-internal register; the controller never polls it | yes (fixed captured value) |

The controller only ever uses ids 0 to 4; ids 5 and 6 are extra registers the IO box answers
but nothing on the bus asks for, so their meaning is not known (the STM32 firmware was not
available).

Flag byte, confirmed from both the capture and the controller firmware:

- **bit 5 (`0x20`)** read/write marker: set by the controller on writes (id 2, id 3 send, id 4),
  mirrored in the reply (`0x60` on a write).
- **bit 4 (`0x10`)** "no data": on an id 3 poll reply it means the answer is not ready and the
  controller abandons the exchange; it is 0 otherwise. The real box answers an empty id 3 poll
  with `0x40` (bit 4 clear), which this component now matches.
- **bit 3 (`0x08`)** the IO box sets it to reject an **unknown id or an unsupported write**
  (seen as `0x48` / `0x68`); the controller decodes the bit but ignores it.
- The address byte is `source<<4 | dest`: `0x01` controller to box, `0x10` box to controller.

**id 4 resets the Wi-Fi module.** A write to id 4 makes the STM32 drop the module's EN/RST
lines for about 400 ms; the module then reboots normally (GPIO0 released high, so into its own
firmware, not the ROM bootloader). Any `cmd` and any payload trigger it. The controller
documents id 4 as a one-shot sent only during provisioning, and in the disassembly the only
caller is gated by a flag that nothing sets, so in normal operation the controller never sends
it. There is no bus command that enters the ROM bootloader, so the module cannot be put into
flash mode over the bus.

## Troubleshooting

**Everything shows "unknown"**
1. Check "Controller online" and "Packets received from BioMax". If both are zero, check the wiring (A/B, direction pin, ground).
2. Make sure the controller has the IO box option enabled and the real IO box is disconnected.
3. "Invalid packets received" counting up means wrong polarity or noise.
4. Check "Last request from BioMax" / "Last reply to BioMax" and the ESPHome logs.
5. Stove data (not settings) can take up to 5 minutes after the ESP starts.

**Packets received, none sent:** the controller is polling but the ESP does not answer. Check
the direction pin wiring and that `flow_control_pin` matches your board.

**Wi-Fi Module: no data, counters at 0:** the STM32 only forwards what the controller sends, so
the counters stay at 0 until the controller is connected and has the Wi-Fi option enabled.

**Build fails:** make sure `secrets.yaml` has `wifi_ssid`, `wifi_password`, `biomax_ap_password`
and `biomax_api_key`. With the Home Assistant install, the ESPHome machine needs internet access
to GitHub and the `ref:` must be `main` or an existing release tag. With the manual copy, `biomax-iobox-*.yaml`,
`packages/` and `components/` must all be in the ESPHome config folder.

## Development

Host tests for the framing and the emulation:

```bash
ARDUINOJSON_DIR=<ArduinoJson src dir> esphome/tests/run.sh
```

The ArduinoJson headers are in `<config>/.esphome/build/<device>/managed_components/bblanchon__arduinojson/src`
after any ESPHome build.

### Layout

- `esphome/components/biomax/`: the ESPHome component.
- `esphome/packages/biomax-common.yaml`: shared by all builds (network, API, stove data, settings, diagnostics).
- `esphome/packages/biomax-iobox.yaml`: IO Box entities (relay, triac, simulated inputs); not used by the Wi-Fi Module build.
- `esphome/packages/board-*.yaml`: board and UART pins.
- `esphome/biomax-iobox-*.yaml`, `esphome/biomax-wifi-wrf01.yaml`: local configs built from these files.
- `esphome/install/`: configs that pull the latest release (`main`) from GitHub.

### Releasing

GitHub `main` is what users install, so push it there only as part of a release.

1. Set `biomax_version` in `esphome/packages/biomax-common.yaml` and add an entry to `CHANGELOG.md`.
2. Commit, then `git tag -a vX.Y.Z -m vX.Y.Z` and push `main` and the tag to both remotes.
3. `gh release create vX.Y.Z --title vX.Y.Z --notes "..."` (the changelog entry).

## Planned

See [TODO.md](TODO.md): real inputs and outputs on the ESP (temperature sensor, contact, relay and
triac), and testing the Wi-Fi Module build with a stove controller.

## License

MIT, see [LICENSE](LICENSE).

This project is not affiliated with or endorsed by the maker of BioMax stoves. "BioMax" is used
only to name the hardware this project works with.

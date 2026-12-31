# Changelog

## v1.5.1 – 2026-12-31

- Fan curve card: an orange dot shows the current fan output on the curve, with the fan speed in rpm.
  The card also finds a renamed fan sensor on the same device, and says why when it has no value.
- The card now runs in a real Home Assistant with the Wi-Fi Module build.
- The firmware is unchanged except for its version number.

## v1.5.0 – 2026-12-31

- New: a dashboard card that draws the fan curve while you change it. See "Fan curve card" in the
  README. Tested in a browser with simulated values, not yet in Home Assistant with a stove.
- New: Home Assistant can show an update when a newer release is on GitHub. See "Update notification"
  in the README. It works from this version on, because it needs the next item.
- New: "Firmware version" (diagnostic), the version of this project running on the device.
- Changed: the install files follow the latest release, so an update only needs **Install** in ESPHome.
  For an existing device, change `ref: v...` and `@v...` in its YAML to `main` and add
  `refresh: always` to both (see the README).

## v1.4.1 – 2026-12-28

- Removed: "Minimum burner output", "Fan speed low limit" and "Fan speed high limit". They always
  stayed unknown, because the controller (firmware 1.40.1 and 1.41) does not send these values. See
  "MIN. PERF." on the stove for the minimum output. This corrects the notes of v1.3.1 and v1.4.0.

## v1.4.0 – 2026-12-28

- New: "Controller software version" (diagnostic), for example 1.40.1.

## v1.3.1 – 2026-12-28

- Fix: "Minimum burner output" showed the hardware version, "Hardware version" showed part of the
  software version, and the fan speed limits stayed unknown. The controller numbers these values
  41 to 44, not 38 to 41. Only the display was wrong; nothing on the stove was changed.
- README: how to open the hidden service menu on the stove, and what its unlabelled button does.

## v1.3.0 – 2026-12-28

- New: "Alarm", "Alarm active" and "Boiler state" show the alarm and the state as readable text.
- New: "Start", "Stop" and "Reset alarm" buttons and a "Last command" status. Start is disabled by
  default. Overheating and burner/pellet shaft alarms cannot be reset remotely, a failed start-up
  only once until the stove has burned again. See "Remote control" in the README.
- Start, Stop and the signal strength (v1.2.1) are tested on a real stove with the Wi-Fi Module
  build. Reset alarm is not tested yet, and the ESP32 builds are only compiled and host-tested.

## v1.2.1 – 2026-12-28

- Fix: the stove showed a Wi-Fi signal strength of -1000. The controller asks for it every 30 s and
  now gets the real value (dBm).
- Wi-Fi Module build: tested with a stove controller: stove data, reading and changing settings.

## v1.2.0 – 2026-12-28

- **Before updating: add `biomax_ap_password` (8 characters or more) to your ESPHome secrets.** The
  build fails without it.
- New: when the Wi-Fi cannot be reached, the device opens the access point "BioMax Setup", where you
  can enter another Wi-Fi. No serial flashing needed after a Wi-Fi change.
- The device no longer reboots after 15 minutes without Wi-Fi or Home Assistant.
- The controller gets the device's real IP address in the link status instead of `0.0.0.0`.
- README: ids 5 and 6 are marked as emulated (since v1.1.0).
- Host-tested and compiled for all boards; the new parts are not yet tested on real hardware. The
  Wi-Fi Module build stays beta until it is tested with a stove controller.

## v1.1.0 – 2026-12-24

- **New: BioMax Wi-Fi Module build (beta).** ESPHome on the IO box's own WRF01-M24A Wi-Fi module
  (ESP8266, 2 MB flash), with the original IO box left in place (`link: wifi_module`). Install
  file: `esphome/install/biomax-wifi-wrf01.yaml`. Boots, joins Wi-Fi and connects to Home
  Assistant on a real IO box; not yet tested with a stove controller sending data. The first
  flash has to go over serial; see the README.
- IO Box: answers the undocumented read-only registers id 5 and id 6 with the values the
  original IO box returns.
- README: bus command map (ids 0–6, flag bits, id 4 resets the Wi-Fi module) and the measured
  WRF01 pinout, UART, power-on sequence and flash size.

## v1.0.1 – 2026-12-24

- Fix: when no Wi-Fi/cloud answer is pending, the ESP now answers an id3 poll with flags `0x40`
  and an empty payload, like the original IO box does (it used to set the no-data bit, `0x50`).
  Checked against a capture of the original IO box.

## v1.0.0 – 2026-12-21

First release.

- **BioMax IO Box**: an ESP32 replaces the BioMax IO box on the controller's RS-485 port.
  Tested on a real stove with a Seeed XIAO ESP32-C3; the ESP32-C6 build compiles but is untested.
- Stove data: boiler, flue and hot-water temperature, flame light, burner output, fan, silo
  content, ignitions, state and alarm code.
- IO box emulation: relay and triac states commanded by the controller, simulated hot-water
  temperature and external start/stop contact.
- All 38 controller settings can be read and changed from Home Assistant.
- Diagnostics: packet counters, controller online, last request and reply.
- Install from the Home Assistant ESPHome add-on with one YAML file (`esphome/install/`).
- MIT license.

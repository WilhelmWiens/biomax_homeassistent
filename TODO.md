# TODO

## Real I/O on the IO Box ESP

Today the IO Box variant simulates the IO box's inputs and only reports its outputs. Add an option
to map each IO-box function to real hardware on the ESP, next to the simulated entities:

- **Hot-water temperature input**: take the value from any ESPHome sensor (for example
  `hotwater_sensor: <sensor id>`, such as an NTC on the ADC or a DS18B20) instead of the
  "Simulated hot-water temperature" number.
- **External start/stop contact**: take it from a GPIO `binary_sensor` instead of the
  "Simulated external input" switch.
- **Relay and triac outputs**: drive ESPHome `output`s (GPIO relay, triac or SSR) with the states
  the controller commands, so the ESP can switch the loads the original IO box switched.
- Wiring and safety notes for mains-side loads; host tests in `esphome/tests/iobox_test.cpp`.

## Wi-Fi Module build: test with a controller

The Wi-Fi Module build (`link: wifi_module`, beta since v1.1.0) boots on a real IO box, joins
Wi-Fi and connects to Home Assistant. Still to check with a stove controller on the bus:

- [x] Update over Wi-Fi: the module boots and returns in Home Assistant.
- [x] Controller connected, its Wi-Fi option on: "Controller online" is on, the packet counter rises.
- [x] Stove data: plausible values, a new report about every 10 s.
- [x] Settings: all 38 load; a harmless change (hot-water setpoint by 1 °C) is confirmed, then restored.
- [ ] Controller restart: data and settings return without touching the module.
- [ ] Module restart: data returns; note how long it takes.
- [ ] Home Assistant stopped for more than 15 minutes: the module does not reboot.
- [ ] Wi-Fi switched off at the router: "BioMax Setup" opens, takes another Wi-Fi, and the module reconnects.
- [ ] The controller's Wi-Fi screen shows connected; note whether the real IP appears.
- [ ] The controller shows a real Wi-Fi signal strength (about -30 to -90) instead of -1000 (fixed after v1.2.0).

Then drop "beta".

## Remote control: test at the stove

Stand at the stove for these tests.

- [ ] Stop while burning: the stove stops, "Last command" shows confirmed.
- [ ] Start when stopped (enable the button first): the stove starts, "Last command" shows confirmed.
- [ ] Reset alarm at the next real alarm (do not provoke one): the alarm clears, the stove stays stopped.

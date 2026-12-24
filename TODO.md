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
Wi-Fi and connects to Home Assistant. Still to check with a stove controller on the bus: the
stove data, the settings, and the DeviceDrive `setup`/`status` answers. Then drop "beta".

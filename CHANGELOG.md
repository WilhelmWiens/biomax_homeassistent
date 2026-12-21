# Changelog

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

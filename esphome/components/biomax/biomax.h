#pragma once

#include <vector>

#include "esphome/components/binary_sensor/binary_sensor.h"
#include "esphome/components/button/button.h"
#include "esphome/components/number/number.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/switch/switch.h"
#include "esphome/components/text_sensor/text_sensor.h"
#include "esphome/components/uart/uart.h"
#include "esphome/core/component.h"
#include "esphome/core/helpers.h"
#include "esphome/core/preferences.h"
#include "iobox.h"

namespace esphome::biomax {

class BioMax;

class SimulatedTemperature : public number::Number, public Parented<BioMax> {
 protected:
  void control(float value) override;
};

class SimulatedInput : public switch_::Switch, public Parented<BioMax> {
 protected:
  void write_state(bool state) override;
};

class CommandButton : public button::Button, public Parented<BioMax> {
 public:
  void set_command(biomax_protocol::Command command) { command_ = command; }

 protected:
  void press_action() override;
  biomax_protocol::Command command_{biomax_protocol::Command::NONE};
};

class Setting : public number::Number, public Parented<BioMax> {
 public:
  void set_parameter(uint8_t parameter) { parameter_ = parameter; }
  uint8_t get_parameter() const { return parameter_; }
  // Shown value = controller value * scale.
  void set_scale(float scale) { scale_ = scale; }
  float get_scale() const { return scale_; }

 protected:
  void control(float value) override;
  uint8_t parameter_{0};
  float scale_{1.0f};
};

class BioMax : public Component, public uart::UARTDevice {
 public:
  void setup() override;
  void loop() override;
  void dump_config() override;

  void set_boiler_state_sensor(sensor::Sensor *sensor) { sensors_[0] = sensor; }
  void set_boiler_temperature_sensor(sensor::Sensor *sensor) { sensors_[1] = sensor; }
  void set_flue_temperature_sensor(sensor::Sensor *sensor) { sensors_[2] = sensor; }
  void set_hotwater_temperature_sensor(sensor::Sensor *sensor) { sensors_[3] = sensor; }
  void set_flame_sensor(sensor::Sensor *sensor) { sensors_[4] = sensor; }
  void set_performance_sensor(sensor::Sensor *sensor) { sensors_[5] = sensor; }
  void set_alarm_sensor(sensor::Sensor *sensor) { sensors_[7] = sensor; }
  void set_silo_sensor(sensor::Sensor *sensor) { sensors_[8] = sensor; }
  void set_ignitions_sensor(sensor::Sensor *sensor) { sensors_[9] = sensor; }
  void set_fan_speed_sensor(sensor::Sensor *sensor) { sensors_[13] = sensor; }
  void set_fan_output_sensor(sensor::Sensor *sensor) { sensors_[14] = sensor; }
  void set_language_sensor(sensor::Sensor *sensor) { sensors_[10] = sensor; }
  void set_thermal_switch_sensor(sensor::Sensor *sensor) { sensors_[11] = sensor; }
  void set_ash_endstop_sensor(sensor::Sensor *sensor) { sensors_[12] = sensor; }
  void set_external_input_sensor(sensor::Sensor *sensor) { sensors_[15] = sensor; }
  void set_fuse_status_sensor(sensor::Sensor *sensor) { sensors_[16] = sensor; }
  void set_auger_sensor(sensor::Sensor *sensor) { sensors_[17] = sensor; }
  void set_igniter_sensor(sensor::Sensor *sensor) { sensors_[18] = sensor; }
  // Read-only controller settings (report ids 41 to 44).
  void set_report_sensor(uint8_t parameter, sensor::Sensor *sensor) { report_sensors_[parameter - biomax_protocol::FIRST_READ_ONLY_ID] = sensor; }

  void set_relay_output_binary_sensor(binary_sensor::BinarySensor *sensor) { relay_output_ = sensor; }
  void set_triac_output_binary_sensor(binary_sensor::BinarySensor *sensor) { triac_output_ = sensor; }
  void set_controller_online_binary_sensor(binary_sensor::BinarySensor *sensor) { controller_online_ = sensor; }
  void set_rx_frames_sensor(sensor::Sensor *sensor) { rx_frames_ = sensor; }
  void set_tx_frames_sensor(sensor::Sensor *sensor) { tx_frames_ = sensor; }
  void set_rx_errors_sensor(sensor::Sensor *sensor) { rx_errors_ = sensor; }
  void set_rx_bytes_sensor(sensor::Sensor *sensor) { rx_bytes_ = sensor; }
  void set_tx_bytes_sensor(sensor::Sensor *sensor) { tx_bytes_ = sensor; }
  void set_last_request_text_sensor(text_sensor::TextSensor *sensor) { last_request_ = sensor; }
  void set_alarm_active_binary_sensor(binary_sensor::BinarySensor *sensor) { alarm_active_ = sensor; }
  void set_alarm_text_text_sensor(text_sensor::TextSensor *sensor) { alarm_text_ = sensor; }
  void set_boiler_state_text_text_sensor(text_sensor::TextSensor *sensor) { boiler_state_text_ = sensor; }
  void set_last_command_text_sensor(text_sensor::TextSensor *sensor) { last_command_ = sensor; }
  void set_software_version_text_sensor(text_sensor::TextSensor *sensor) { software_version_ = sensor; }
  void set_last_reply_text_sensor(text_sensor::TextSensor *sensor) { last_reply_ = sensor; }

  void set_simulated_temperature_number(SimulatedTemperature *number, float initial) {
    simulated_temperature_ = number;
    initial_temperature_ = initial;
  }
  void set_simulated_input_switch(SimulatedInput *input) { simulated_input_ = input; }
  void add_setting(Setting *setting) { settings_.push_back(setting); }

  void set_simulated_temperature(float celsius);
  void set_status_interval(uint32_t seconds) { io_.set_status_interval(seconds); }
  void set_wifi_module_link(bool wifi_module) {
    io_.set_link(wifi_module ? biomax_protocol::Link::WIFI_MODULE : biomax_protocol::Link::IO_BOX);
  }
  void set_simulated_input(bool closed) { io_.set_input_closed(closed); }
  void push_setting(Setting *setting, float value);
  void request_command(biomax_protocol::Command command);

 protected:
  void publish_status_(uint32_t now);
  void publish_state_texts_();
  void publish_command_();
  void publish_outputs_();
  void publish_settings_();
  void publish_diagnostics_(uint32_t now);
  void update_network_();

  biomax_protocol::IoBox io_;
  sensor::Sensor *sensors_[biomax_protocol::STATUS_COUNT]{};
  binary_sensor::BinarySensor *relay_output_{nullptr};
  binary_sensor::BinarySensor *triac_output_{nullptr};
  binary_sensor::BinarySensor *controller_online_{nullptr};
  static constexpr size_t REPORT_SENSOR_COUNT = biomax_protocol::REPORT_COUNT - biomax_protocol::FIRST_READ_ONLY_ID;
  sensor::Sensor *report_sensors_[REPORT_SENSOR_COUNT]{};
  sensor::Sensor *rx_frames_{nullptr};
  sensor::Sensor *tx_frames_{nullptr};
  sensor::Sensor *rx_errors_{nullptr};
  sensor::Sensor *rx_bytes_{nullptr};
  sensor::Sensor *tx_bytes_{nullptr};
  text_sensor::TextSensor *last_request_{nullptr};
  text_sensor::TextSensor *last_reply_{nullptr};
  binary_sensor::BinarySensor *alarm_active_{nullptr};
  text_sensor::TextSensor *alarm_text_{nullptr};
  text_sensor::TextSensor *boiler_state_text_{nullptr};
  text_sensor::TextSensor *last_command_{nullptr};
  text_sensor::TextSensor *software_version_{nullptr};
  SimulatedTemperature *simulated_temperature_{nullptr};
  SimulatedInput *simulated_input_{nullptr};
  std::vector<Setting *> settings_;

  ESPPreferenceObject temperature_preference_;
  float initial_temperature_{20.0f};
  ESPPreferenceObject start_failure_preference_;
  bool start_failure_reset_used_{false};

  uint32_t status_seq_{0};
  uint32_t outputs_seq_{0};
  uint32_t command_seq_{0};
  uint32_t cfg_seq_{0};
  uint32_t settings_failed_{0};
  uint32_t last_status_{0};
  uint32_t last_diagnostics_{0};
  bool have_status_{false};
  bool online_published_{false};
  bool online_{false};
};

}  // namespace esphome::biomax

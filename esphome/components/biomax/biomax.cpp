#include "biomax.h"

#include <cmath>

#include "esphome/components/network/util.h"
#ifdef USE_WIFI
#include "esphome/components/wifi/wifi_component.h"
#endif
#include "esphome/core/hal.h"
#include "esphome/core/log.h"

namespace esphome::biomax {

static const char *const TAG = "biomax";
static constexpr uint32_t STATUS_TIMEOUT_MS = 900000;
static constexpr uint32_t DIAGNOSTICS_INTERVAL_MS = 5000;

void SimulatedTemperature::control(float value) {
  this->parent_->set_simulated_temperature(value);
  this->publish_state(value);
}

void SimulatedInput::write_state(bool state) {
  this->parent_->set_simulated_input(state);
  this->publish_state(state);
}

void CommandButton::press_action() { this->parent_->request_command(this->command_); }

void Setting::control(float value) { this->parent_->push_setting(this, value); }

void BioMax::set_simulated_temperature(float celsius) {
  this->io_.set_temperature(celsius);
  this->temperature_preference_.save(&celsius);
}

void BioMax::request_command(biomax_protocol::Command command) { this->io_.request_command(command, millis()); }

void BioMax::push_setting(Setting *setting, float value) {
  const uint8_t parameter = setting->get_parameter();
  float raw = value / setting->get_scale();
  if (!biomax_protocol::setting_is_float(parameter))
    raw = std::ceil(raw - 1e-3f);  // always round up to the next controller step
  if (!this->io_.push_setting(parameter, raw)) {
    ESP_LOGW(TAG, "Setting %u rejected: %.3f is out of range", parameter, value);
    return;
  }
  setting->publish_state(raw * setting->get_scale());
}

void BioMax::setup() {
  char mac[MAC_ADDRESS_PRETTY_BUFFER_SIZE];
  this->io_.set_mac(get_mac_address_pretty_into_buffer(mac));

  // In flash, not RTC memory: the limit has to survive a power cut.
  this->start_failure_preference_ = global_preferences->make_preference<bool>(fnv1_hash("biomax_start_failure"), true);
  if (!this->start_failure_preference_.load(&this->start_failure_reset_used_))
    this->start_failure_reset_used_ = false;
  this->io_.set_start_failure_reset_used(this->start_failure_reset_used_);
  if (this->last_command_ != nullptr)
    this->last_command_->publish_state(this->io_.command_result());

  float temperature = this->initial_temperature_;
  this->temperature_preference_ = global_preferences->make_preference<float>(fnv1_hash("biomax_simulated_temperature"));
  if (!this->temperature_preference_.load(&temperature))
    temperature = this->initial_temperature_;
  this->io_.set_temperature(temperature);
  if (this->simulated_temperature_ != nullptr)
    this->simulated_temperature_->publish_state(temperature);

  if (this->simulated_input_ != nullptr) {
    const auto initial = this->simulated_input_->get_initial_state_with_restore_mode();
    const bool closed = initial.has_value() && *initial;
    this->io_.set_input_closed(closed);
    this->simulated_input_->publish_state(closed);
  }
}

void BioMax::dump_config() {
  ESP_LOGCONFIG(TAG, "BioMax %s",
                this->io_.link() == biomax_protocol::Link::WIFI_MODULE ? "Wi-Fi module (WRF01) emulation"
                                                                       : "IO-box emulation");
  ESP_LOGCONFIG(TAG, "  Settings: %u", static_cast<unsigned>(this->settings_.size()));
}

void BioMax::loop() {
  const uint32_t now = millis();
  uint8_t byte;
  while (this->available()) {
    if (!this->read_byte(&byte)) {
      ESP_LOGW(TAG, "UART read failed");
      break;
    }
    this->io_.on_byte(byte, now);
  }
  this->io_.poll(now);

  if (!this->io_.tx().empty()) {
    this->write_array(this->io_.tx().data(), this->io_.tx().size());
    this->io_.clear_tx();
  }

  this->publish_status_(now);
  this->publish_command_();
  this->publish_outputs_();
  this->publish_settings_();
  this->publish_diagnostics_(now);
}

void BioMax::publish_status_(uint32_t now) {
  if (this->io_.status_seq() != this->status_seq_) {
    this->status_seq_ = this->io_.status_seq();
    for (size_t i = 0; i < biomax_protocol::STATUS_COUNT; ++i)
      if (this->sensors_[i] != nullptr)
        this->sensors_[i]->publish_state(this->io_.status()[i]);
    this->publish_state_texts_();
    if (this->io_.status_found()) {
      this->last_status_ = now;
      this->have_status_ = true;
    } else {
      ESP_LOGW(TAG, "Status report has no supported numeric values");
    }
  }

  if (this->have_status_ && static_cast<uint32_t>(now - this->last_status_) > STATUS_TIMEOUT_MS) {
    for (auto *entity : this->sensors_)
      if (entity != nullptr)
        entity->publish_state(NAN);
    if (this->alarm_text_ != nullptr)
      this->alarm_text_->publish_state("Unknown");
    if (this->boiler_state_text_ != nullptr)
      this->boiler_state_text_->publish_state("Unknown");
    if (this->alarm_active_ != nullptr)
      this->alarm_active_->invalidate_state();
    this->have_status_ = false;
    ESP_LOGW(TAG, "BioMax status is stale");
  }
}

void BioMax::publish_state_texts_() {
  const float state = this->io_.status()[0];
  const float alarm = this->io_.status()[7];
  if (this->boiler_state_text_ != nullptr && std::isfinite(state)) {
    const std::string text = biomax_protocol::boiler_state_text(static_cast<int>(state));
    if (this->boiler_state_text_->state != text)
      this->boiler_state_text_->publish_state(text);
  }
  if (!std::isfinite(alarm))
    return;
  if (this->alarm_text_ != nullptr) {
    const std::string text = biomax_protocol::alarm_text(static_cast<int>(alarm));
    if (this->alarm_text_->state != text)
      this->alarm_text_->publish_state(text);
  }
  if (this->alarm_active_ != nullptr)
    this->alarm_active_->publish_state(static_cast<int>(alarm) != 0);
}

void BioMax::publish_command_() {
  if (this->io_.start_failure_reset_used() != this->start_failure_reset_used_) {
    this->start_failure_reset_used_ = this->io_.start_failure_reset_used();
    this->start_failure_preference_.save(&this->start_failure_reset_used_);
    global_preferences->sync();
  }
  if (this->io_.command_seq() == this->command_seq_)
    return;
  this->command_seq_ = this->io_.command_seq();
  ESP_LOGI(TAG, "%s", this->io_.command_result().c_str());
  if (this->last_command_ != nullptr)
    this->last_command_->publish_state(this->io_.command_result());
}

void BioMax::publish_outputs_() {
  if (this->io_.outputs_seq() == this->outputs_seq_)
    return;
  this->outputs_seq_ = this->io_.outputs_seq();
  if (this->relay_output_ != nullptr)
    this->relay_output_->publish_state(this->io_.relay());
  if (this->triac_output_ != nullptr)
    this->triac_output_->publish_state(this->io_.triac());
}

void BioMax::publish_settings_() {
  const bool failed = this->io_.settings_failed() != this->settings_failed_;
  if (failed) {
    this->settings_failed_ = this->io_.settings_failed();
    ESP_LOGW(TAG, "The controller did not confirm a setting; showing its reported values");
  }
  if (this->io_.cfg_seq() == this->cfg_seq_ && !failed)
    return;
  this->cfg_seq_ = this->io_.cfg_seq();
  if (this->software_version_ != nullptr && !this->io_.software_version().empty() &&
      this->software_version_->state != this->io_.software_version())
    this->software_version_->publish_state(this->io_.software_version());
  for (auto *setting : this->settings_)
    if (this->io_.cfg_known(setting->get_parameter()))
      setting->publish_state(this->io_.cfg_value(setting->get_parameter()) * setting->get_scale());
  for (size_t i = 0; i < REPORT_SENSOR_COUNT; ++i)
    if (this->report_sensors_[i] != nullptr && this->io_.cfg_known(biomax_protocol::FIRST_READ_ONLY_ID + i))
      this->report_sensors_[i]->publish_state(this->io_.cfg_value(biomax_protocol::FIRST_READ_ONLY_ID + i));
}

void BioMax::update_network_() {
#ifdef USE_WIFI
  if (wifi::global_wifi_component != nullptr)
    this->io_.set_rssi(wifi::global_wifi_component->wifi_rssi());
#endif
#ifdef USE_NETWORK
  // Not connected includes "only the fallback access point is up": keep the last station address.
  if (!network::is_connected())
    return;
  for (const auto &ip : network::get_ip_addresses()) {
    if (ip.is_set() && ip.is_ip4()) {
      char text[network::IP_ADDRESS_BUFFER_SIZE];
      this->io_.set_ip(ip.str_to(text));
      return;
    }
  }
#endif
}

void BioMax::publish_diagnostics_(uint32_t now) {
  const bool online = this->io_.online(now);
  if (this->controller_online_ != nullptr && (!this->online_published_ || online != this->online_)) {
    this->controller_online_->publish_state(online);
    this->online_published_ = true;
  }
  this->online_ = online;

  if (static_cast<uint32_t>(now - this->last_diagnostics_) < DIAGNOSTICS_INTERVAL_MS)
    return;
  this->last_diagnostics_ = now;
  this->update_network_();
  if (this->rx_frames_ != nullptr)
    this->rx_frames_->publish_state(this->io_.rx_frames());
  if (this->tx_frames_ != nullptr)
    this->tx_frames_->publish_state(this->io_.tx_frames());
  if (this->rx_errors_ != nullptr)
    this->rx_errors_->publish_state(this->io_.rx_errors());
  if (this->rx_bytes_ != nullptr)
    this->rx_bytes_->publish_state(this->io_.rx_bytes());
  if (this->tx_bytes_ != nullptr)
    this->tx_bytes_->publish_state(this->io_.tx_bytes());
  if (this->last_request_ != nullptr && this->last_request_->state != this->io_.last_rx())
    this->last_request_->publish_state(this->io_.last_rx());
  if (this->last_reply_ != nullptr && this->last_reply_->state != this->io_.last_tx())
    this->last_reply_->publish_state(this->io_.last_tx());
}

}  // namespace esphome::biomax

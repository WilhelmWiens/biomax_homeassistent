#pragma once

#include <ArduinoJson.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include "protocol.h"

namespace biomax_protocol {

constexpr uint8_t CONTROLLER_ADDRESS = 0x01;
constexpr uint8_t MODULE_ADDRESS = 0x10;
constexpr size_t STATUS_COUNT = 19;
// cfg_data_1 report: ids 0..37, then id 38 three times with the software version (for example 1, 40, 1),
// then 41. The controller also prepares 42 to 44 (fan speed limits, minimum output), but its message
// format only has room for 42 values, so they are never sent (firmware 1.40.1 and 1.41).
constexpr size_t REPORT_COUNT = 42;
constexpr uint8_t FIRST_READ_ONLY_ID = 41;  // hardware version
constexpr size_t SETTING_COUNT = 38;  // cfg_data_1 ids 0..37 can be written
constexpr uint32_t FRAME_GAP_MS = 1000;
constexpr uint32_t ONLINE_TIMEOUT_MS = 30000;
constexpr uint32_t REPORT_RETRY_MS = 60000;
constexpr uint8_t MAX_PUSH_ATTEMPTS = 3;
// Wi-Fi module link: a JSON message without 0x04 terminator is processed after this idle time.
constexpr uint32_t JSON_GAP_MS = 200;
constexpr size_t MAX_JSON_SIZE = 2048;

// Where the ESP sits:
//  IO_BOX:      replaces the whole IO box on the controller's RS-485 bus (binary frames, ids 0..4).
//  WIFI_MODULE: replaces the WRF01-M24A Wi-Fi module inside the IO box. The IO box CPU tunnels the
//               controller's id 3 JSON; every message is JSON text terminated by 0x04, no framing.
enum class Link : uint8_t { IO_BOX, WIFI_MODULE };

// Remote commands. An unsent one expires; a sent one is never repeated.
constexpr uint32_t COMMAND_EXPIRY_MS = 30000;
constexpr uint32_t COMMAND_REACTION_MS = 35000;
// The controller waits 10 s for an id 3 answer; an older one must not reach it later.
constexpr uint32_t ANSWER_LIFETIME_MS = 10000;

enum class Command : uint8_t { NONE, START, STOP, RESET_ALARM };

// Boiler states (status id 0) of the controller firmware.
enum BoilerState : int { STOPPED = 0, WAITING, AIR_CLEANING, START_UP, BURNING, PAUSING, ALARM, RECOVERY };

inline const char *command_name(Command command) {
  switch (command) {
    case Command::START:
      return "Start";
    case Command::STOP:
      return "Stop";
    case Command::RESET_ALARM:
      return "Reset alarm";
    default:
      return "None";
  }
}

inline std::string boiler_state_text(int state) {
  static const char *const TEXTS[] = {"Stopped", "Waiting", "Air cleaning", "Start-up",
                                      "Burning", "Pausing", "Alarm",        "Recovery"};
  if (state >= STOPPED && state <= RECOVERY)
    return TEXTS[state];
  return "Unknown state (" + std::to_string(state) + ")";
}

// Alarm codes (status id 7) of the controller firmware; nullptr for a code it is not known to use.
inline const char *known_alarm_text(int code) {
  switch (code) {
    case 0:
      return "No alarm";
    case 1:
      return "Overheating";
    case 2:
      return "Burner disconnected or pellet shaft hot";
    case 4:
      return "Start-up failed or no fuel";
    case 5:
      return "No fuel";
    case 6:
      return "Ash plate fault";
    case 7:
      return "Boiler temperature sensor missing";
    case 8:
      return "Boiler temperature sensor defective";
    case 9:
      return "Flue temperature sensor missing";
    case 10:
      return "Flue temperature sensor defective";
    case 12:
      return "Flue fan fault";
    case 13:
      return "Controller fuse blown";
    case 14:
      return "Auger calibration needed";
    case 15:
      return "IO box not responding";
    default:
      return nullptr;
  }
}

inline std::string alarm_text(int code) {
  const char *text = known_alarm_text(code);
  return text != nullptr ? text : "Unknown alarm (" + std::to_string(code) + ")";
}

inline bool setting_is_float(uint8_t id) { return id >= 35 && id <= 37; }

inline bool setting_is_u16(uint8_t id) {
  return id == 1 || id == 2 || id == 4 || id == 7 || id == 8 || id == 9 || id == 10 || id == 14 || id == 17;
}

// Emulates the BioMax IO box: answers the controller's polls, simulates its
// inputs and relays settings to the controller through the Wi-Fi/cloud channel.
class IoBox {
 public:
  void set_temperature(float celsius) { temperature_ = celsius; }
  void set_input_closed(bool closed) { input_closed_ = closed; }
  // Seconds between the controller's status reports; 0 leaves the controller's default.
  void set_status_interval(uint32_t seconds) { status_interval_s_ = seconds; }
  // Station IP address reported to the controller in the link status.
  void set_ip(const std::string &ip) { ip_ = ip; }
  // MAC address and signal strength (dBm) reported to the controller, which shows the signal.
  void set_mac(const std::string &mac) { mac_ = mac; }
  void set_rssi(int rssi) { rssi_ = rssi; }
  float temperature() const { return temperature_; }
  bool input_closed() const { return input_closed_; }

  // Queue a setting for the controller. Returns false if id or value is not acceptable.
  bool push_setting(uint8_t id, float value) {
    if (id >= SETTING_COUNT || !std::isfinite(value))
      return false;
    if (!setting_is_float(id)) {
      const long rounded = std::lround(value);
      if (rounded < 0 || rounded > (setting_is_u16(id) ? 65535 : 255))
        return false;
      value = static_cast<float>(rounded);
    }
    pending_[id] = {true, 0, value};
    return true;
  }

  // Queue a remote command. It is checked against the next status report and sent with its answer.
  void request_command(Command command, uint32_t now) {
    if (command == Command::NONE)
      return;
    if (command != Command::STOP && command_ != Command::NONE && command_ != command) {
      set_command_result_(command, std::string("refused, ") + command_name(command_) + " is waiting");
      return;
    }
    if (command != Command::STOP && sent_ != Command::NONE) {
      set_command_result_(command, std::string("refused, ") + command_name(sent_) + " is in progress");
      return;
    }
    command_ = command;
    command_ms_ = now;
    set_command_result_(command, "waiting for the next stove report");
  }
  const std::string &command_result() const { return command_result_; }
  uint32_t command_seq() const { return command_seq_; }

  // Alarm 4 (start-up failed) can be reset once until the stove has burned again. Keep this over restarts.
  void set_start_failure_reset_used(bool used) { start_failure_reset_used_ = used; }
  bool start_failure_reset_used() const { return start_failure_reset_used_; }

  void set_link(Link link) { link_ = link; }
  Link link() const { return link_; }

  void on_byte(uint8_t byte, uint32_t now) {
    if (link_ == Link::WIFI_MODULE) {
      on_json_byte_(byte, now);
      return;
    }
    if (static_cast<uint32_t>(now - last_byte_) > FRAME_GAP_MS)
      decoder_.reset();
    last_byte_ = now;
    ++rx_bytes_;
    const Result result = decoder_.feed(byte);
    if (result == Result::FRAME) {
      handle_frame_(now);
    } else if (result == Result::INVALID) {
      ++rx_errors_;
      last_rx_ = "invalid frame";
    }
  }

  // Call regularly: ends overdue commands and finishes an unterminated JSON message after an idle gap
  // (Wi-Fi module link).
  void poll(uint32_t now) {
    expire_commands_(now);
    if (link_ == Link::WIFI_MODULE && !json_rx_.empty() && static_cast<uint32_t>(now - last_byte_) > JSON_GAP_MS)
      finish_json_(now);
  }

  const std::vector<uint8_t> &tx() const { return tx_; }
  void clear_tx() { tx_.clear(); }

  bool online(uint32_t now) const {
    return seen_frame_ && static_cast<uint32_t>(now - last_frame_ms_) < ONLINE_TIMEOUT_MS;
  }

  bool outputs_known() const { return outputs_known_; }
  bool relay() const { return relay_; }
  bool triac() const { return triac_; }
  uint32_t outputs_seq() const { return outputs_seq_; }

  const float *status() const { return status_; }
  bool status_found() const { return status_found_; }
  uint32_t status_seq() const { return status_seq_; }

  bool cfg_known(uint8_t id) const { return id < REPORT_COUNT && cfg_known_[id]; }
  float cfg_value(uint8_t id) const { return cfg_[id]; }
  uint32_t cfg_seq() const { return cfg_seq_; }
  // For example "1.40.1"; empty until the first settings report.
  const std::string &software_version() const { return software_version_; }
  uint32_t settings_failed() const { return settings_failed_; }

  uint32_t rx_frames() const { return rx_frames_; }
  uint32_t rx_errors() const { return rx_errors_; }
  uint32_t rx_bytes() const { return rx_bytes_; }
  uint32_t tx_frames() const { return tx_frames_; }
  uint32_t tx_bytes() const { return tx_bytes_; }
  const std::string &last_rx() const { return last_rx_; }
  const std::string &last_tx() const { return last_tx_; }

 private:
  struct Pending {
    bool active;
    uint8_t attempts;
    float value;
  };

  static constexpr const char *RESULT_OK = R"({"devicedrive":{"result":"OK"}})";
  static constexpr uint32_t ID5_VALUE = 0x000027d8;  // captured from the original IO box
  static constexpr uint32_t ID6_VALUE = 0x00000001;  // captured from the original IO box
  static constexpr const char *CLOUD_OK = R"({"response":"OK","cfg_data":false})";
  static constexpr const char *CLOUD_REPORT_NOW = R"({"response":"OK","cfg_data":true})";

  void handle_frame_(uint32_t now) {
    const uint8_t *frame = decoder_.data();
    const size_t size = decoder_.size();
    char text[48];
    if (size < 6)
      return;
    if (frame[0] != CONTROLLER_ADDRESS) {
      std::snprintf(text, sizeof(text), "ignored frame from address 0x%02x", frame[0]);
      last_rx_ = text;
      return;
    }
    ++rx_frames_;
    last_frame_ms_ = now;
    seen_frame_ = true;

    const uint8_t id = frame[1];
    const uint8_t flags = frame[2];
    const uint8_t cmd = frame[3];
    const uint8_t *payload = frame + 4;
    const size_t length = size - 6;
    const bool write = (flags & 0x20) != 0;
    uint8_t value[4];

    switch (id) {
      case 0:
        last_rx_ = "id0 temperature read";
        put_float_be(temperature_, value);
        std::snprintf(text, sizeof(text), "id0 temperature %.1f", temperature_);
        reply_(id, flags, 3, value, 4, text);
        break;
      case 1:
        last_rx_ = "id1 input read";
        // Bit 0 is set while the contact is open; the controller inverts it.
        value[0] = value[1] = value[2] = 0;
        value[3] = input_closed_ ? 0 : 1;
        std::snprintf(text, sizeof(text), "id1 input %s", input_closed_ ? "closed" : "open");
        reply_(id, flags, 1, value, 4, text);
        break;
      case 2: {
        uint32_t outputs = 0;
        for (size_t i = 0; i < length && i < 4; ++i)
          outputs |= static_cast<uint32_t>(payload[i]) << (8 * i);
        const bool relay = (outputs & 1) != 0;
        const bool triac = (outputs & 2) != 0;
        if (!outputs_known_ || relay != relay_ || triac != triac_)
          ++outputs_seq_;
        outputs_known_ = true;
        relay_ = relay;
        triac_ = triac;
        std::snprintf(text, sizeof(text), "id2 outputs relay=%d triac=%d", relay, triac);
        last_rx_ = text;
        echo_(id, flags, cmd, payload, length, "id2 ack");
        break;
      }
      case 3:
        if (write) {
          handle_json_(payload, length, now);
          reply_(id, flags, 4, nullptr, 0, "id3 ack");
        } else if (response_.empty() || static_cast<uint32_t>(now - response_ms_) > ANSWER_LIFETIME_MS) {
          response_.clear();
          reply_(id, flags, 4, nullptr, 0, "id3 no data");
        } else {
          std::snprintf(text, sizeof(text), "id3 json answer %u bytes", static_cast<unsigned>(response_.size()));
          reply_(id, flags, 4, reinterpret_cast<const uint8_t *>(response_.data()), response_.size(), text);
          response_.clear();
        }
        break;
      case 4:
        last_rx_ = "id4 init";
        echo_(id, flags, cmd, payload, length, "id4 ack");
        break;
      case 5:
      case 6: {
        // Read-only registers the original IO box answers but the controller never polls.
        // Their meaning is unknown; these are the fixed values captured from real hardware
        // (big-endian, reported as a cmd-1 value). See README "Bus command map".
        const uint32_t reg = id == 5 ? ID5_VALUE : ID6_VALUE;
        for (size_t i = 0; i < 4; ++i)
          value[i] = static_cast<uint8_t>(reg >> (8 * (3 - i)));
        std::snprintf(text, sizeof(text), "id%u register 0x%08x", id, reg);
        last_rx_ = text;
        reply_(id, flags, 1, value, 4, text);
        break;
      }
      default:
        std::snprintf(text, sizeof(text), "id%u unsupported", id);
        last_rx_ = text;
        break;
    }
  }

  void on_json_byte_(uint8_t byte, uint32_t now) {
    last_byte_ = now;
    ++rx_bytes_;
    if (byte == 0x04 || byte == 0x00) {
      finish_json_(now);
      return;
    }
    // Skip boot-loader noise and whitespace between messages: a message starts with '{'.
    if (json_rx_.empty() && byte != '{')
      return;
    if (json_rx_.size() >= MAX_JSON_SIZE) {
      json_rx_.clear();
      ++rx_errors_;
      last_rx_ = "json too long";
      return;
    }
    json_rx_ += static_cast<char>(byte);
  }

  void finish_json_(uint32_t now) {
    if (json_rx_.empty())
      return;
    ++rx_frames_;
    last_frame_ms_ = now;
    seen_frame_ = true;
    handle_json_(reinterpret_cast<const uint8_t *>(json_rx_.data()), json_rx_.size(), now);
    json_rx_.clear();
    // Send the answer straight back; each message already ends with 0x04.
    size_t messages = 0;
    for (char c : response_)
      if (c == '\x04')
        ++messages;
    tx_.insert(tx_.end(), response_.begin(), response_.end());
    tx_frames_ += static_cast<uint32_t>(messages);
    tx_bytes_ += static_cast<uint32_t>(response_.size());
    char text[48];
    std::snprintf(text, sizeof(text), "json answer, %u message(s)", static_cast<unsigned>(messages));
    last_tx_ = text;
    response_.clear();
  }

  void echo_(uint8_t id, uint8_t flags, uint8_t cmd, const uint8_t *payload, size_t length, const char *what) {
    uint8_t value[4] = {0, 0, 0, 0};
    for (size_t i = 0; i < length && i < 4; ++i)
      value[i] = payload[i];
    const bool has_value = cmd >= 1 && cmd <= 3;
    reply_(id, flags, cmd, has_value ? value : nullptr, has_value ? 4 : 0, what);
  }

  void reply_(uint8_t id, uint8_t request_flags, uint8_t cmd, const uint8_t *payload, size_t length,
              const char *what) {
    std::vector<uint8_t> body;
    body.reserve(4 + length);
    body.push_back(MODULE_ADDRESS);
    body.push_back(id);
    body.push_back(static_cast<uint8_t>(0x40 | (request_flags & 0x20)));
    body.push_back(cmd);
    if (length != 0)
      body.insert(body.end(), payload, payload + length);
    std::vector<uint8_t> wire(2 * (body.size() + 2) + 4);
    const size_t size = encode_frame(body.data(), body.size(), wire.data(), wire.size());
    if (size == 0)
      return;
    tx_.insert(tx_.end(), wire.begin(), wire.begin() + size);
    ++tx_frames_;
    tx_bytes_ += static_cast<uint32_t>(size);
    last_tx_ = what;
  }

  void add_response_(const char *json) {
    response_ += json;
    response_ += '\x04';
  }

  // Link status for the controller. It is always GOT_IP, also while Wi-Fi is down: how the controller
  // reacts to the original module's other states (CONNECTING, NO_AP_FOUND, ...) is untested.
  void add_link_up_() {
    const std::string status = R"({"devicedrive":{"status":{"connection_status":"GOT_IP","connection_ip":")" + ip_ +
                               R"(","local_visibility":"OFF","last_error_code":"NONE","last_error_msg":"NONE",)"
                               R"("successful_transfer_cnt":"0","subscribed":0}}})";
    add_response_(status.c_str());
  }

  // The controller asks for the signal strength every 30 s with silent_connect. It checks the order of
  // the keys and needs the value as a string; until it gets one it shows -1000.
  void add_signal_() {
    const std::string state = R"({"configuration":{"mac":")" + mac_ + R"("},"device_state":{"rssi":")" +
                              std::to_string(rssi_) + R"("}})";
    add_response_(state.c_str());
  }

  // Answer to a controller report: a cloud acknowledgement, optionally carrying settings.
  void add_cloud_answer_(uint32_t now) {
    std::string settings;
    char item[40];
    for (size_t id = 0; id < SETTING_COUNT; ++id) {
      Pending &pending = pending_[id];
      if (!pending.active)
        continue;
      if (pending.attempts >= MAX_PUSH_ATTEMPTS) {
        pending.active = false;
        ++settings_failed_;
        continue;
      }
      ++pending.attempts;
      if (setting_is_float(static_cast<uint8_t>(id)))
        std::snprintf(item, sizeof(item), "\"%03u\":%.6f", static_cast<unsigned>(id), pending.value);
      else
        std::snprintf(item, sizeof(item), "\"%03u\":%ld", static_cast<unsigned>(id), std::lround(pending.value));
      if (!settings.empty())
        settings += ',';
      settings += item;
    }
    std::string answer = R"({"response":"OK")";
    if (!settings.empty()) {
      // The controller sends its settings back about 2.5 s after applying them.
      want_report_ = false;
      awaiting_report_ = true;
      report_request_ms_ = now;
      answer += R"(,"cfg_data_1":{)" + settings + "}";
    } else if (want_report_ || (awaiting_report_ && static_cast<uint32_t>(now - report_request_ms_) > REPORT_RETRY_MS)) {
      want_report_ = false;
      awaiting_report_ = true;
      report_request_ms_ = now;
      answer += R"(,"cfg_data":true)";
    } else {
      answer += R"(,"cfg_data":false)";
    }
    if (want_interval_ && status_interval_s_ != 0) {
      // The controller reports every 5 minutes unless told otherwise.
      want_interval_ = false;
      answer += R"(,"service":{"interval":)" + std::to_string(status_interval_s_) + "}";
    }
    answer += "}";
    add_response_(answer.c_str());
  }

  void handle_json_(const uint8_t *data, size_t length, uint32_t now) {
    while (length != 0 && (data[length - 1] == 0x04 || data[length - 1] == 0))
      --length;
    response_.clear();
    response_ms_ = now;
    JsonDocument document;
    if (deserializeJson(document, data, length)) {
      last_rx_ = "id3 json invalid";
      ++rx_errors_;
      add_response_(RESULT_OK);
      return;
    }
    if (document["status_info"].is<JsonObject>()) {
      last_rx_ = "id3 json status_info";
      handle_status_(document["status_info"].as<JsonObject>());
      const char *run_mode = next_run_mode_(now);
      if (run_mode != nullptr) {
        // Alone in its answer: settings, the report request and the interval wait for the next one.
        const std::string answer =
            std::string(R"({"response":"OK","cfg_data":false,"service":{"run_mode":")") + run_mode + R"("}})";
        add_response_(answer.c_str());
      } else {
        add_cloud_answer_(now);
      }
    } else if (document["cfg_data_1"].is<JsonObject>()) {
      last_rx_ = "id3 json cfg_data_1";
      read_software_version_(std::string(reinterpret_cast<const char *>(data), length));
      handle_report_(document["cfg_data_1"].as<JsonObject>());
      add_cloud_answer_(now);
    } else if (!document["cfg_req"].isNull()) {
      last_rx_ = "id3 json cfg_req";
      add_cloud_answer_(now);
    } else if (!document["ConnectCode"].isNull()) {
      last_rx_ = "id3 json connect code";
      add_response_(CLOUD_OK);
    } else if (document["devicedrive"].is<JsonObject>()) {
      JsonObject drive = document["devicedrive"].as<JsonObject>();
      const std::string command = drive["command"] | "";
      last_rx_ = "id3 json devicedrive " + command;
      if (command == "status") {
        want_report_ = true;
        want_interval_ = true;
        add_link_up_();
      } else if (command == "setup" && !drive["silent_connect"].isNull()) {
        add_response_(RESULT_OK);
        add_signal_();
      } else if (command == "setup" && std::string(drive["visibility"] | "") == "0") {
        add_response_(RESULT_OK);
        add_link_up_();
      } else {
        add_response_(RESULT_OK);
      }
    } else {
      last_rx_ = "id3 json unknown";
      add_response_(RESULT_OK);
    }
  }

  void set_command_result_(Command command, const std::string &result) {
    command_result_ = std::string(command_name(command)) + ": " + result;
    ++command_seq_;
  }

  void expire_commands_(uint32_t now) {
    if (sent_ != Command::NONE && static_cast<uint32_t>(now - sent_ms_) > COMMAND_REACTION_MS) {
      const Command command = sent_;
      sent_ = Command::NONE;
      if (command_ == Command::NONE)
        set_command_result_(command, "no reaction from the stove");
    }
    if (command_ != Command::NONE && static_cast<uint32_t>(now - command_ms_) > COMMAND_EXPIRY_MS) {
      set_command_result_(command_, "expired, not sent");
      command_ = Command::NONE;
    }
  }

  // Why a command must not be sent in this state, or nullptr if it may.
  const char *refusal_(Command command, int state, int alarm) const {
    if (command == Command::RESET_ALARM) {
      if (alarm == 0 || state != ALARM)
        return "no alarm";
      if (alarm == 1 || alarm == 2)
        return "reset this alarm at the stove";
      if (known_alarm_text(alarm) == nullptr)
        return "unknown alarm, reset it at the stove";
      if (alarm == 4 && start_failure_reset_used_)
        return "start-up failed again, check the burner at the stove";
      return nullptr;
    }
    // During an alarm the controller takes both start and stop as "clear the alarm".
    if (alarm != 0 || state == ALARM)
      return "alarm active";
    if (command == Command::START && state != STOPPED)
      return "not stopped";
    if (command == Command::STOP && state == STOPPED)
      return "already stopped";
    if (state < STOPPED || state > RECOVERY)
      return "unknown boiler state";
    return nullptr;
  }

  // Called with every status report: follows up the sent command and returns the run_mode to send, if any.
  const char *next_run_mode_(uint32_t now) {
    expire_commands_(now);
    if (!std::isfinite(status_[0]) || !std::isfinite(status_[7]))
      return nullptr;
    const int state = static_cast<int>(status_[0]);
    const int alarm = static_cast<int>(status_[7]);
    if (state == BURNING)
      start_failure_reset_used_ = false;

    if ((sent_ == Command::START && state != STOPPED && state != ALARM) ||
        (sent_ == Command::STOP && state == STOPPED) || (sent_ == Command::RESET_ALARM && alarm == 0)) {
      set_command_result_(sent_, "confirmed");
      sent_ = Command::NONE;
    } else if (sent_ == Command::START && state == ALARM) {
      set_command_result_(sent_, "the stove went into alarm");
      sent_ = Command::NONE;
    }

    if (command_ == Command::NONE)
      return nullptr;
    // The controller ignores a stop while it is still stopped: hold it until the start has taken effect.
    if (command_ == Command::STOP && sent_ == Command::START && state == STOPPED)
      return nullptr;
    const Command command = command_;
    command_ = Command::NONE;
    const char *refusal = refusal_(command, state, alarm);
    if (refusal != nullptr) {
      set_command_result_(command, std::string("refused, ") + refusal);
      return nullptr;
    }
    if (command == Command::RESET_ALARM && alarm == 4)
      start_failure_reset_used_ = true;
    sent_ = command;
    sent_ms_ = now;
    set_command_result_(command, "sent");
    // "stop" also resets an alarm. Unlike "start" it cannot light the stove if the alarm is already gone.
    return command == Command::START ? "start" : "stop";
  }

  void handle_status_(JsonObject status) {
    char key[4];
    bool found = false;
    for (size_t i = 0; i < STATUS_COUNT; ++i) {
      std::snprintf(key, sizeof(key), "%03u", static_cast<unsigned>(i));
      JsonVariant value = status[key];
      status_[i] = std::numeric_limits<float>::quiet_NaN();
      if (value.is<double>()) {
        const double number = value.as<double>();
        if (std::isfinite(number)) {
          status_[i] = static_cast<float>(number);
          found = true;
        }
      }
    }
    status_found_ = found;
    ++status_seq_;
  }

  // The settings report has the key "038" three times: major, minor and patch of the controller's
  // software version. A JSON object keeps only the last one, so read them in order from the text.
  void read_software_version_(const std::string &text) {
    static const std::string KEY = "\"038\":";
    long parts[3];
    size_t count = 0;
    for (size_t at = text.find(KEY); at != std::string::npos; at = text.find(KEY, at + KEY.size())) {
      const char *start = text.c_str() + at + KEY.size();
      char *end = nullptr;
      const long value = std::strtol(start, &end, 10);
      if (count == 3 || end == start || value < 0 || value > 999)
        return;
      parts[count++] = value;
    }
    if (count != 3)
      return;
    // Written like the controller does: 1.40.1, but 1.41 without a patch number.
    char version[16];
    if (parts[2] != 0)
      std::snprintf(version, sizeof(version), "%ld.%02ld.%ld", parts[0], parts[1], parts[2]);
    else
      std::snprintf(version, sizeof(version), "%ld.%02ld", parts[0], parts[1]);
    software_version_ = version;
  }

  void handle_report_(JsonObject report) {
    for (JsonPair item : report) {
      char *end = nullptr;
      const std::string name = item.key().c_str();
      const unsigned long id = std::strtoul(name.c_str(), &end, 10);
      if (name.empty() || *end != '\0' || id >= REPORT_COUNT || !item.value().is<double>())
        continue;
      const float value = static_cast<float>(item.value().as<double>());
      cfg_[id] = value;
      cfg_known_[id] = true;
      Pending &pending = pending_[id < SETTING_COUNT ? id : 0];
      if (id < SETTING_COUNT && pending.active && std::fabs(pending.value - value) < 1e-4f)
        pending.active = false;
    }
    want_report_ = false;
    awaiting_report_ = false;
    ++cfg_seq_;
  }

  Link link_{Link::IO_BOX};
  std::string json_rx_;
  Decoder decoder_;
  uint32_t last_byte_{0};
  uint32_t last_frame_ms_{0};
  bool seen_frame_{false};

  std::string ip_{"0.0.0.0"};
  std::string mac_{"00:00:00:00:00:00"};
  int rssi_{-127};
  float temperature_{20.0f};
  bool input_closed_{false};

  bool outputs_known_{false};
  bool relay_{false};
  bool triac_{false};
  uint32_t outputs_seq_{0};

  float status_[STATUS_COUNT]{};
  bool status_found_{false};
  uint32_t status_seq_{0};

  float cfg_[REPORT_COUNT]{};
  bool cfg_known_[REPORT_COUNT]{};
  uint32_t cfg_seq_{0};
  std::string software_version_;
  Pending pending_[SETTING_COUNT]{};
  bool want_interval_{true};
  uint32_t status_interval_s_{0};
  bool want_report_{true};
  bool awaiting_report_{false};
  uint32_t report_request_ms_{0};
  uint32_t settings_failed_{0};

  Command command_{Command::NONE};  // waiting for a status report
  uint32_t command_ms_{0};
  Command sent_{Command::NONE};  // waiting for the stove's reaction
  uint32_t sent_ms_{0};
  std::string command_result_{"None"};
  uint32_t command_seq_{0};
  bool start_failure_reset_used_{false};

  std::string response_;
  uint32_t response_ms_{0};
  std::vector<uint8_t> tx_;

  uint32_t rx_frames_{0};
  uint32_t rx_errors_{0};
  uint32_t rx_bytes_{0};
  uint32_t tx_frames_{0};
  uint32_t tx_bytes_{0};
  std::string last_rx_;
  std::string last_tx_;
};

}  // namespace biomax_protocol

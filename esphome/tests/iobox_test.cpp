#include "../components/biomax/iobox.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

using namespace biomax_protocol;

struct Reply {
  uint8_t addr, id, flags, cmd;
  std::vector<uint8_t> payload;
};

static uint32_t now_ms = 5000;

static std::vector<uint8_t> wire(std::vector<uint8_t> body) {
  std::vector<uint8_t> out(2 * (body.size() + 2) + 4);
  out.resize(encode_frame(body.data(), body.size(), out.data(), out.size()));
  return out;
}

static std::vector<uint8_t> request(uint8_t id, uint8_t flags, uint8_t cmd, std::vector<uint8_t> payload = {},
                                    uint8_t addr = CONTROLLER_ADDRESS) {
  std::vector<uint8_t> body{addr, id, flags, cmd};
  body.insert(body.end(), payload.begin(), payload.end());
  return wire(body);
}

static std::vector<uint8_t> json_write(const std::string &text, bool terminator = true) {
  std::vector<uint8_t> payload(text.begin(), text.end());
  if (terminator)
    payload.push_back(0x04);
  return request(3, 0x20, 4, payload);
}

static void feed(IoBox &box, const std::vector<uint8_t> &bytes) {
  for (uint8_t byte : bytes)
    box.on_byte(byte, now_ms);
}

static std::vector<Reply> take_replies(IoBox &box) {
  std::vector<Reply> replies;
  Decoder decoder;
  for (uint8_t byte : box.tx()) {
    if (decoder.feed(byte) == Result::FRAME) {
      const uint8_t *f = decoder.data();
      replies.push_back({f[0], f[1], f[2], f[3], std::vector<uint8_t>(f + 4, f + decoder.size() - 2)});
    }
  }
  box.clear_tx();
  return replies;
}

static Reply one_reply(IoBox &box) {
  auto replies = take_replies(box);
  assert(replies.size() == 1);
  return replies[0];
}

static std::string text(const Reply &reply) { return std::string(reply.payload.begin(), reply.payload.end()); }

static size_t count_of(const std::string &haystack, char c) {
  size_t n = 0;
  for (char x : haystack)
    n += x == c;
  return n;
}

// Run one controller JSON exchange: write, then poll for the answer.
static std::string exchange(IoBox &box, const std::string &json) {
  feed(box, json_write(json));
  const Reply ack = one_reply(box);
  assert(ack.id == 3 && ack.flags == 0x60 && ack.cmd == 4 && ack.payload.empty());
  feed(box, request(3, 0x00, 4));
  const Reply answer = one_reply(box);
  assert(answer.id == 3 && answer.flags == 0x40 && answer.cmd == 4);
  return text(answer);
}

static float be_float(const std::vector<uint8_t> &p) {
  assert(p.size() == 4);
  const uint32_t bits = uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
  float value;
  std::memcpy(&value, &bits, 4);
  return value;
}

static void test_polls() {
  IoBox box;
  feed(box, request(0, 0x00, 3));
  Reply r = one_reply(box);
  assert(r.addr == MODULE_ADDRESS && r.id == 0 && r.flags == 0x40 && r.cmd == 3);
  assert(be_float(r.payload) == 20.0f);

  box.set_temperature(26.73f);
  feed(box, request(0, 0x00, 3));
  assert(std::fabs(be_float(one_reply(box).payload) - 26.73f) < 0.001f);

  // Bytes that need stuffing must survive the round trip (0x7e7d7e7d is a finite float).
  const uint32_t tricky = 0x7e7d7e7d;
  float value;
  std::memcpy(&value, &tricky, 4);
  box.set_temperature(value);
  feed(box, request(0, 0x00, 3));
  assert(one_reply(box).payload == (std::vector<uint8_t>{0x7e, 0x7d, 0x7e, 0x7d}));

  feed(box, request(1, 0x00, 1));
  r = one_reply(box);
  assert(r.id == 1 && r.flags == 0x40 && r.cmd == 1);
  assert((r.payload == std::vector<uint8_t>{0, 0, 0, 1}));
  box.set_input_closed(true);
  feed(box, request(1, 0x00, 1));
  assert((one_reply(box).payload == std::vector<uint8_t>{0, 0, 0, 0}));

  feed(box, request(4, 0x20, 1, {1, 0, 0, 0}));
  r = one_reply(box);
  assert(r.id == 4 && r.flags == 0x60 && r.cmd == 1);

  // id5 and id6: read-only registers with the fixed values captured from the original IO box.
  feed(box, request(5, 0x00, 1));
  r = one_reply(box);
  assert(r.id == 5 && r.flags == 0x40 && r.cmd == 1);
  assert((r.payload == std::vector<uint8_t>{0x00, 0x00, 0x27, 0xd8}));
  feed(box, request(6, 0x00, 1));
  r = one_reply(box);
  assert(r.id == 6 && r.flags == 0x40 && r.cmd == 1);
  assert((r.payload == std::vector<uint8_t>{0x00, 0x00, 0x00, 0x01}));

  feed(box, request(9, 0x00, 1));
  assert(box.tx().empty());
  assert(box.last_rx() == "id9 unsupported");
}

static void test_outputs() {
  IoBox box;
  assert(!box.outputs_known());
  feed(box, request(2, 0x20, 1, {1, 0, 0, 0}));
  Reply r = one_reply(box);
  assert(r.id == 2 && r.flags == 0x60 && r.cmd == 1 && (r.payload == std::vector<uint8_t>{1, 0, 0, 0}));
  assert(box.outputs_known() && box.relay() && !box.triac());
  const uint32_t seq = box.outputs_seq();
  feed(box, request(2, 0x20, 1, {1, 0, 0, 0}));
  take_replies(box);
  assert(box.outputs_seq() == seq);
  feed(box, request(2, 0x20, 1, {2, 0, 0, 0}));
  take_replies(box);
  assert(!box.relay() && box.triac() && box.outputs_seq() == seq + 1);
  assert(box.last_rx() == "id2 outputs relay=0 triac=1");
}

static void test_counters_and_echo() {
  IoBox box;
  const auto poll = request(1, 0x00, 1);
  feed(box, poll);
  feed(box, poll);
  assert(box.rx_frames() == 2 && box.tx_frames() == 2 && box.rx_bytes() == 2 * poll.size());
  const size_t sent = box.tx().size();
  assert(box.tx_bytes() == sent);

  // The module's own frames coming back on the bus (echo) must not be answered or counted.
  const std::vector<uint8_t> echo = box.tx();
  box.clear_tx();
  feed(box, echo);
  assert(box.tx().empty() && box.rx_frames() == 2);

  auto corrupt = poll;
  corrupt[4] ^= 1;
  feed(box, corrupt);
  feed(box, poll);  // shares the delimiter with the corrupt frame's end
  assert(box.rx_errors() == 1 && box.rx_frames() == 3);

  assert(!box.online(now_ms + 30001));
  assert(box.online(now_ms + 29999));
  assert(!IoBox().online(now_ms));
}

static void test_framing_gaps() {
  IoBox box;
  const auto poll = request(1, 0x00, 1);
  for (size_t i = 0; i < poll.size(); ++i) {
    if (i == 4)
      now_ms += 5;
    box.on_byte(poll[i], now_ms);
  }
  assert(box.rx_frames() == 1);
  take_replies(box);

  for (size_t i = 0; i < poll.size(); ++i) {
    if (i == 4)
      now_ms += 1001;  // too long a pause inside a frame
    box.on_byte(poll[i], now_ms);
  }
  assert(box.rx_frames() == 1 && box.tx().empty());
}

static void test_status_info() {
  IoBox box;
  const std::string answer = exchange(box, R"({"status_info":{"000":4,"001":60.2,"003":45.5,"007":12,"013":"2500"}})");
  // The first report asks the controller to send all its settings.
  assert(answer == std::string(R"({"response":"OK","cfg_data":true})") + '\x04');
  assert(box.status_seq() == 1 && box.status_found());
  assert(box.status()[0] == 4 && std::fabs(box.status()[1] - 60.2f) < 0.01f);
  assert(std::fabs(box.status()[3] - 45.5f) < 0.01f && box.status()[7] == 12);
  assert(std::isnan(box.status()[13]) && std::isnan(box.status()[2]));
  assert(box.last_rx() == "id3 json status_info");

  const std::string again = exchange(box, R"({"status_info":{"000":4}})");
  assert(again == std::string(R"({"response":"OK","cfg_data":false})") + '\x04');

  exchange(box, R"({"status_info":{"001":"65"}})");
  assert(!box.status_found() && box.status_seq() == 3);

  // Garbage must not change state and still gets a well-formed answer.
  const uint32_t errors = box.rx_errors();
  const std::string garbage = exchange(box, R"({"status_info":)");
  assert(garbage == std::string(R"({"devicedrive":{"result":"OK"}})") + '\x04');
  assert(box.rx_errors() == errors + 1 && box.status_seq() == 3);
}

static void test_devicedrive() {
  IoBox box;
  std::string a = exchange(box, R"({"devicedrive":{"command":"status"}})");
  assert(count_of(a, '\x04') == 1 && a.find(R"("connection_status":"GOT_IP")") != std::string::npos);
  assert(box.last_rx() == "id3 json devicedrive status");

  assert(a == std::string(R"({"devicedrive":{"status":{"connection_status":"GOT_IP","connection_ip":"0.0.0.0","local_visibility":"OFF","last_error_code":"NONE","last_error_msg":"NONE","successful_transfer_cnt":"0","subscribed":0}}})") + '\x04');

  // Once known, the real address is reported, also in the second message of a setup answer.
  box.set_ip("192.168.1.23");
  a = exchange(box, R"({"devicedrive":{"command":"status"}})");
  assert(a.find(R"("connection_ip":"192.168.1.23")") != std::string::npos);
  a = exchange(box, R"({"devicedrive":{"command":"setup", "visibility":"0", "ssl_enabled":"1"}})");
  assert(count_of(a, '\x04') == 2 && a.find(R"("connection_ip":"192.168.1.23")") > a.find('\x04'));
  assert(a.find("192.168.1.23") != std::string::npos);

  // silent_connect asks for the signal strength; the controller checks this exact structure.
  box.set_mac("AA:BB:CC:DD:EE:FF");
  box.set_rssi(-61);
  a = exchange(box, R"({"devicedrive":{"command":"setup", "silent_connect":"0"}})");
  assert(a == std::string(R"({"devicedrive":{"result":"OK"}})") + '\x04' +
                  R"({"configuration":{"mac":"AA:BB:CC:DD:EE:FF"},"device_state":{"rssi":"-61"}})" + '\x04');

  a = exchange(box, R"({"devicedrive":{"command":"introspect", "interfaces":["com.danotek.dtx9006","","",""]}})");
  assert(a == std::string(R"({"devicedrive":{"result":"OK"}})") + '\x04');

  a = exchange(box, R"({"devicedrive":{"command":"setup", "network_ssid":"x", "network_pwd":"secret", "product_key":"k", "ssl_enabled":"1"}})");
  assert(count_of(a, '\x04') == 1 && a.find("result") != std::string::npos);
  assert(box.last_rx() == "id3 json devicedrive setup");  // never includes the password

  a = exchange(box, R"({"devicedrive":{"command":"setup", "visibility":"-1", "ssl_enabled":"1"}})");
  assert(count_of(a, '\x04') == 1);
  a = exchange(box, R"({"devicedrive":{"command":"setup", "visibility":"0", "ssl_enabled":"1"}})");
  assert(count_of(a, '\x04') == 2 && a.find("result") < a.find("GOT_IP"));
  a = exchange(box, R"({"devicedrive":{"command":"setup", "silent_connect":"0"}})");
  assert(count_of(a, '\x04') == 2);

  a = exchange(box, R"({"ConnectCode" : 1234})");
  assert(count_of(a, '\x04') == 1 && a.find("response") != std::string::npos);

  // Polling again without a pending answer gets an empty reply with flags 0x40, as from the
  // original IO box (bit 4 stays 0).
  feed(box, request(3, 0x00, 4));
  const Reply r = one_reply(box);
  assert(r.flags == 0x40 && r.cmd == 4 && r.payload.empty());
}

static void test_settings() {
  IoBox box;
  assert(!box.push_setting(38, 1) && !box.push_setting(0, NAN) && !box.push_setting(0, -1) &&
         !box.push_setting(0, 256) && !box.push_setting(10, 65536) && box.push_setting(10, 65535));
  assert(box.push_setting(35, 5.5f) && box.push_setting(0, 65.4f));

  exchange(box, R"({"devicedrive":{"command":"status"}})");  // controller (re)started: ask for its settings
  // Pending settings go out with the next report; both integer and float formats.
  std::string a = exchange(box, R"({"status_info":{"000":4}})");
  assert(a == std::string(R"({"response":"OK","cfg_data_1":{"000":65,"010":65535,"035":5.500000}})") + '\x04');

  // The controller confirms by reporting its settings after applying them.
  feed(box, json_write(R"({"cfg_data_1":{"000":65,"010":65535,"035":5.500000,"036":0.005000,"038":1,"038":40,"038":1,"041":4,"042":500,"043":1800,"044":18}})"));
  take_replies(box);
  assert(box.cfg_seq() == 1 && box.cfg_known(0) && box.cfg_value(0) == 65 && box.cfg_value(41) == 4);
  assert(box.cfg_value(42) == 500 && box.cfg_value(43) == 1800 && box.cfg_value(44) == 18 && !box.cfg_known(39));
  assert(std::fabs(box.cfg_value(36) - 0.005f) < 1e-6f && !box.cfg_known(1));
  a = exchange(box, R"({"status_info":{"000":4}})");
  assert(a == std::string(R"({"response":"OK","cfg_data":false})") + '\x04');

  // A controller restart (new handshake) makes us read its settings again.
  exchange(box, R"({"devicedrive":{"command":"status"}})");
  a = exchange(box, R"({"status_info":{"000":4}})");
  assert(a == std::string(R"({"response":"OK","cfg_data":true})") + '\x04');
}

static void test_unconfirmed_setting_is_dropped() {
  IoBox box;
  exchange(box, R"({"status_info":{"000":4}})");
  assert(box.push_setting(0, 70));
  for (int i = 0; i < MAX_PUSH_ATTEMPTS; ++i) {
    assert(exchange(box, R"({"status_info":{"000":4}})").find(R"("000":70)") != std::string::npos);
    assert(box.settings_failed() == 0);
  }
  const std::string a = exchange(box, R"({"status_info":{"000":4}})");
  assert(a.find("cfg_data_1") == std::string::npos && box.settings_failed() == 1);
}

static void test_status_interval() {
  IoBox box;
  box.set_status_interval(10);
  // Sent once with the first answer so the controller stops waiting 5 minutes between reports.
  assert(exchange(box, R"({"status_info":{"000":4}})") ==
         std::string(R"({"response":"OK","cfg_data":true,"service":{"interval":10}})") + '\x04');
  assert(exchange(box, R"({"status_info":{"000":4}})").find("service") == std::string::npos);
  // A controller restart forgets it, so the handshake queues it again.
  exchange(box, R"({"devicedrive":{"command":"status"}})");
  assert(exchange(box, R"({"cfg_req":"now"})").find(R"("service":{"interval":10})") != std::string::npos);
}

static void test_report_retry() {
  IoBox box;
  exchange(box, R"({"status_info":{"000":4}})");  // report requested
  now_ms += 59000;
  assert(exchange(box, R"({"status_info":{"000":4}})").find("false") != std::string::npos);
  now_ms += 2000;
  assert(exchange(box, R"({"status_info":{"000":4}})").find("true") != std::string::npos);
}

static std::vector<std::string> take_messages(IoBox &box) {
  std::vector<std::string> messages;
  std::string current;
  for (uint8_t byte : box.tx()) {
    if (byte == 0x04) {
      messages.push_back(current);
      current.clear();
    } else {
      current += static_cast<char>(byte);
    }
  }
  assert(current.empty());
  box.clear_tx();
  return messages;
}

static void feed_text(IoBox &box, const std::string &text) {
  for (char c : text)
    box.on_byte(static_cast<uint8_t>(c), now_ms);
}

static void test_wifi_module_link() {
  IoBox box;
  box.set_link(Link::WIFI_MODULE);
  box.set_status_interval(10);
  assert(!box.online(now_ms));

  // Boot-loader noise before the first message is ignored.
  feed_text(box, "\r\nets Jan  8 2013\r\n");
  assert(box.tx().empty());
  assert(box.rx_frames() == 0 && box.rx_errors() == 0);

  feed_text(box, std::string(R"({"devicedrive":{"command":"status"}})") + '\x04');
  auto messages = take_messages(box);
  assert(messages.size() == 1);
  assert(messages[0].find("GOT_IP") != std::string::npos);
  assert(box.online(now_ms));
  assert(box.rx_frames() == 1 && box.tx_frames() == 1);

  // silent_connect expects two answers.
  feed_text(box, std::string(R"({"devicedrive":{"command":"setup","silent_connect":"0"}})") + '\x04');
  messages = take_messages(box);
  assert(messages.size() == 2);
  assert(messages[0] == R"({"devicedrive":{"result":"OK"}})");
  assert(messages[1].find(R"("device_state":{"rssi":"-127"})") != std::string::npos);

  // status_info is parsed and answered with a cloud ack that asks for the settings and sets the interval.
  feed_text(box, std::string(R"({"status_info":{"000":4,"001":63.5,"007":0}})") + '\x04');
  assert(box.status_found() && box.status()[1] == 63.5f && box.status()[0] == 4.0f);
  messages = take_messages(box);
  assert(messages.size() == 1);
  assert(messages[0].find(R"("cfg_data":true)") != std::string::npos);
  assert(messages[0].find(R"("service":{"interval":10})") != std::string::npos);

  // A message without terminator is finished by the idle gap in poll().
  feed_text(box, R"({"cfg_data_1":{"000":65,"035":5.5}})");
  box.poll(now_ms + 10);
  assert(box.tx().empty());
  box.poll(now_ms + JSON_GAP_MS + 1);
  assert(box.cfg_known(0) && box.cfg_value(0) == 65.0f && box.cfg_value(35) == 5.5f);
  messages = take_messages(box);
  assert(messages.size() == 1);

  // A pushed setting goes out with the next cloud answer.
  assert(box.push_setting(0, 70));
  feed_text(box, std::string(R"({"status_info":{"000":4}})") + '\x04');
  messages = take_messages(box);
  assert(messages[0].find(R"("cfg_data_1":{"000":70})") != std::string::npos);

  // Oversized garbage is dropped and counted.
  feed_text(box, "{" + std::string(MAX_JSON_SIZE + 10, 'x'));
  assert(box.rx_errors() == 1);
}

static std::string status(int state, int alarm = 0) {
  return R"({"status_info":{"000":)" + std::to_string(state) + R"(,"007":)" + std::to_string(alarm) + "}}";
}

// The run_mode in the answer to a status report, or "" if there is none.
static std::string report(IoBox &box, int state, int alarm = 0) {
  now_ms += 10000;
  const std::string a = exchange(box, status(state, alarm));
  assert(count_of(a, '\x04') == 1);
  for (const char *mode : {"start", "stop"})
    if (a == std::string(R"({"response":"OK","cfg_data":false,"service":{"run_mode":")") + mode + R"("}})" + '\x04')
      return mode;
  assert(a.find("run_mode") == std::string::npos);
  return "";
}

static void test_command_states() {
  // Every state and alarm code: only the allowed combinations send something, and only once.
  for (int state = 0; state <= 8; ++state) {
    for (int alarm = 0; alarm <= 16; ++alarm) {
      for (Command command : {Command::START, Command::STOP, Command::RESET_ALARM}) {
        IoBox box;
        assert(report(box, state, alarm).empty());
        box.request_command(command, now_ms);
        std::string expected;
        if (command == Command::START && state == 0 && alarm == 0)
          expected = "start";
        if (command == Command::STOP && state != 0 && state != 6 && state != 8 && alarm == 0)
          expected = "stop";
        if (command == Command::RESET_ALARM && state == 6 && (alarm >= 4 && alarm <= 15 && alarm != 11))
          expected = "stop";
        assert(report(box, state, alarm) == expected);
        const bool refused = box.command_result().find("refused") != std::string::npos;
        assert(refused == expected.empty());
        assert(report(box, state, alarm).empty());
      }
    }
  }
}

static void test_command_result() {
  IoBox box;
  assert(box.command_result() == "None");
  box.request_command(Command::START, now_ms);
  assert(report(box, 0) == "start" && box.command_result() == "Start: sent");
  box.request_command(Command::START, now_ms);  // a second press must not toggle the stove off again
  assert(box.command_result() == "Start: refused, Start is in progress");
  assert(report(box, 0).empty());
  assert(report(box, 2).empty() && box.command_result() == "Start: confirmed");
  box.request_command(Command::STOP, now_ms);
  assert(report(box, 4) == "stop");
  assert(report(box, 0).empty() && box.command_result() == "Stop: confirmed");

  // No reaction: reported, never repeated.
  box.request_command(Command::START, now_ms);
  assert(report(box, 0) == "start");
  for (int i = 0; i < 5; ++i)
    assert(report(box, 0).empty());
  assert(box.command_result() == "Start: no reaction from the stove");

  box.request_command(Command::RESET_ALARM, now_ms);
  assert(report(box, 6, 6) == "stop");
  assert(report(box, 0).empty() && box.command_result() == "Reset alarm: confirmed");
}

static void test_command_queue() {
  // A command that finds no status report expires, on both sides of a reconnect.
  IoBox box;
  box.request_command(Command::START, now_ms);
  now_ms += COMMAND_EXPIRY_MS + 1;
  assert(exchange(box, status(0)).find("run_mode") == std::string::npos);
  assert(box.command_result() == "Start: expired, not sent");
  box.request_command(Command::START, now_ms);
  box.poll(now_ms + COMMAND_EXPIRY_MS);
  assert(box.command_result() == "Start: waiting for the next stove report");
  now_ms += COMMAND_EXPIRY_MS + 1;
  box.poll(now_ms);
  assert(box.command_result() == "Start: expired, not sent" && report(box, 0).empty());

  // Stop replaces a waiting start; a start does not replace a waiting stop.
  box.request_command(Command::START, now_ms);
  box.request_command(Command::STOP, now_ms);
  assert(report(box, 4) == "stop");
  assert(report(box, 0).empty());
  box.request_command(Command::STOP, now_ms);
  box.request_command(Command::START, now_ms);
  assert(box.command_result() == "Start: refused, Stop is waiting");
  assert(report(box, 4) == "stop");
  assert(report(box, 0).empty());

  // Stop right after a start waits until the stove has left "stopped".
  box.request_command(Command::START, now_ms);
  assert(report(box, 0) == "start");
  box.request_command(Command::STOP, now_ms);
  assert(report(box, 0).empty() && report(box, 2) == "stop");
  assert(report(box, 0).empty());

  // Reports without state or alarm send nothing; other messages never carry a command.
  box.request_command(Command::START, now_ms);
  assert(exchange(box, R"({"status_info":{"000":0}})").find("run_mode") == std::string::npos);
  assert(exchange(box, R"({"cfg_req":"now"})").find("run_mode") == std::string::npos);
  assert(report(box, 0) == "start");

  // An answer the controller did not fetch in time is dropped.
  IoBox late;
  late.request_command(Command::START, now_ms);
  feed(late, json_write(status(0)));
  take_replies(late);
  now_ms += ANSWER_LIFETIME_MS + 1;
  feed(late, request(3, 0x00, 4));
  assert(one_reply(late).payload.empty());
}

static void test_start_failure_reset() {
  IoBox box;
  box.request_command(Command::RESET_ALARM, now_ms);
  assert(report(box, 6, 4) == "stop" && box.start_failure_reset_used());
  assert(report(box, 0).empty());
  box.request_command(Command::RESET_ALARM, now_ms);
  assert(report(box, 6, 4).empty());
  assert(box.command_result().find("check the burner") != std::string::npos);
  box.request_command(Command::RESET_ALARM, now_ms);  // other alarms are not affected
  assert(report(box, 6, 6) == "stop");
  assert(report(box, 3).empty() && box.start_failure_reset_used());
  assert(report(box, 4).empty() && !box.start_failure_reset_used());
  IoBox restarted;
  restarted.set_start_failure_reset_used(true);
  restarted.request_command(Command::RESET_ALARM, now_ms);
  assert(report(restarted, 6, 4).empty());
}

static void test_command_keeps_settings() {
  IoBox box;
  box.set_status_interval(10);
  box.push_setting(0, 70);
  box.request_command(Command::STOP, now_ms);
  assert(report(box, 4) == "stop");
  const std::string a = exchange(box, status(0));
  assert(a.find(R"("000":70)") != std::string::npos && a.find(R"("interval":10)") != std::string::npos);
}

static void test_texts() {
  assert(alarm_text(0) == "No alarm" && alarm_text(13) == "Controller fuse blown");
  assert(alarm_text(3) == "Unknown alarm (3)");
  assert(boiler_state_text(0) == "Stopped" && boiler_state_text(7) == "Recovery");
  assert(boiler_state_text(8) == "Unknown state (8)");
}

static void test_software_version() {
  IoBox box;
  const auto version = [&box](const std::string &fields) {
    exchange(box, R"({"cfg_data_1":{"000":65)" + fields + "}}");
    return box.software_version();
  };
  assert(box.software_version().empty());
  // Incomplete or odd reports leave it alone.
  assert(version("").empty() && version(R"(,"038":1)").empty() && version(R"(,"038":1,"038":40)").empty());
  assert(version(R"(,"038":1,"038":40,"038":1,"038":2)").empty() && version(R"(,"038":1,"038":"x","038":1)").empty());
  assert(version(R"(,"037":0.000000,"038":1,"038":40,"038":1,"041":4)") == "1.40.1");
  assert(version("") == "1.40.1");
  assert(version(R"(,"038":1,"038":41,"038":0,"041":4)") == "1.41");
  assert(version(R"(,"038":1,"038":2,"038":3)") == "1.02.3");
  assert(box.cfg_value(41) == 4);
}

int main() {
  test_software_version();
  test_command_states();
  test_command_result();
  test_command_queue();
  test_start_failure_reset();
  test_command_keeps_settings();
  test_texts();
  test_wifi_module_link();
  test_polls();
  test_outputs();
  test_counters_and_echo();
  test_framing_gaps();
  test_status_info();
  test_devicedrive();
  test_settings();
  test_unconfirmed_setting_is_dropped();
  test_report_retry();
  test_status_interval();
}

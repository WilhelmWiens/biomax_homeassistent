#include "../components/biomax/protocol.h"

#include <cassert>
#include <cstdint>
#include <string>
#include <vector>

using biomax_protocol::Decoder;
using biomax_protocol::Result;

static std::vector<uint8_t> frame(std::vector<uint8_t> body) {
  const uint16_t crc = biomax_protocol::crc16(body.data(), body.size());
  body.push_back(static_cast<uint8_t>(crc >> 8));
  body.push_back(static_cast<uint8_t>(crc));
  std::vector<uint8_t> wire{0x7e, body[0]};
  for (size_t i = 1; i < body.size(); ++i) {
    if (body[i] == 0x7d || body[i] == 0x7e) {
      wire.push_back(0x7d);
      wire.push_back(body[i] ^ 0x20);
    } else {
      wire.push_back(body[i]);
    }
  }
  wire.push_back(0x7e);
  return wire;
}

static Result feed(Decoder &decoder, const std::vector<uint8_t> &wire) {
  Result result = Result::NONE;
  for (uint8_t byte : wire) {
    const Result next = decoder.feed(byte);
    if (next != Result::NONE)
      result = next;
  }
  return result;
}

int main() {
  const std::string check = "123456789";
  assert(biomax_protocol::crc16(reinterpret_cast<const uint8_t *>(check.data()), check.size()) == 0x29b1);

  Decoder decoder;
  const std::vector<uint8_t> documented{
      0x7e, 0x01, 0x03, 0x20, 0x04, 0x7b, 0x22, 0x63, 0x66, 0x67, 0x5f, 0x72,
      0x65, 0x71, 0x22, 0x3a, 0x22, 0x6e, 0x6f, 0x77, 0x22, 0x7d, 0x5d, 0x90, 0x52, 0x7e};
  assert(feed(decoder, documented) == Result::FRAME);
  assert(decoder.data()[decoder.size() - 3] == '}');  // This documented example omits EOT.

  // The encoder must reproduce the documented example byte for byte.
  const std::string cfg_req = R"({"cfg_req":"now"})";
  std::vector<uint8_t> body{0x01, 0x03, 0x20, 0x04};
  body.insert(body.end(), cfg_req.begin(), cfg_req.end());
  uint8_t encoded[64];
  const size_t encoded_size = biomax_protocol::encode_frame(body.data(), body.size(), encoded, sizeof(encoded));
  assert(std::vector<uint8_t>(encoded, encoded + encoded_size) == documented);
  assert(biomax_protocol::encode_frame(body.data(), body.size(), encoded, 10) == 0);

  for (uint8_t id = 0; id <= 4; ++id) {
    const auto request = frame({0x01, id, 0x20, 0x04, 0x7d, 0x7e, 0x04});
    assert(feed(decoder, request) == Result::FRAME);
    assert(decoder.data()[4] == 0x7d && decoder.data()[5] == 0x7e && decoder.data()[6] == 0x04);
  }
  assert(feed(decoder, frame({0x10, 3, 0x20, 4, 4})) == Result::FRAME);
  assert(feed(decoder, frame({0x01, 3, 0x00, 4})) == Result::FRAME);

  auto corrupted = frame({1, 3, 0x20, 4, 0x04});
  corrupted[3] ^= 1;
  assert(feed(decoder, corrupted) == Result::INVALID);
  assert(feed(decoder, {0x7e, 1, 3, 0x7d, 0x00, 0x7e}) == Result::INVALID);
  assert(feed(decoder, {0x7e, 1, 3, 0x7d, 0x7e}) == Result::INVALID);
  assert(feed(decoder, {0x7e, 1, 3, 0x7e}) == Result::INVALID);
  std::vector<uint8_t> oversized(2100, 0x11);
  oversized.insert(oversized.begin(), 0x7e);
  oversized.push_back(0x7e);
  assert(feed(decoder, oversized) == Result::INVALID);
  assert(feed(decoder, frame({1, 3, 0x20, 4, 0x04})) == Result::FRAME);
  decoder.reset();
  assert(feed(decoder, {1, 3, 0x20, 4, 4, 0x7e}) == Result::NONE);
}

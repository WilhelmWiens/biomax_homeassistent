#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace biomax_protocol {

constexpr size_t MAX_FRAME_SIZE = 2048;

inline uint16_t crc16(const uint8_t *data, size_t length) {
  uint16_t crc = 0xffff;
  for (size_t i = 0; i < length; ++i) {
    crc ^= static_cast<uint16_t>(data[i]) << 8;
    for (int bit = 0; bit < 8; ++bit)
      crc = static_cast<uint16_t>((crc & 0x8000) ? (crc << 1) ^ 0x1021 : crc << 1);
  }
  return crc;
}

enum class Result { NONE, FRAME, INVALID };

class Decoder {
 public:
  Result feed(uint8_t byte) {
    if (byte == 0x7e) {
      Result result = Result::NONE;
      if (in_frame_ && (size_ || escaped_ || overflow_)) {
        if (!escaped_ && !overflow_ && size_ >= 6 &&
            crc16(data_, size_ - 2) == (static_cast<uint16_t>(data_[size_ - 2]) << 8 | data_[size_ - 1])) {
          frame_size_ = size_;
          result = Result::FRAME;
        } else {
          result = Result::INVALID;
        }
      }
      size_ = 0;
      escaped_ = false;
      overflow_ = false;
      in_frame_ = true;
      return result;
    }
    if (!in_frame_ || overflow_)
      return Result::NONE;
    if (size_ > 0) {
      if (escaped_) {
        escaped_ = false;
        if (byte != 0x5d && byte != 0x5e) {
          overflow_ = true;
          return Result::NONE;
        }
        byte ^= 0x20;
      } else if (byte == 0x7d) {
        escaped_ = true;
        return Result::NONE;
      }
    }
    if (size_ == MAX_FRAME_SIZE) {
      overflow_ = true;
      return Result::NONE;
    }
    data_[size_++] = byte;
    return Result::NONE;
  }

  void reset() {
    size_ = 0;
    frame_size_ = 0;
    in_frame_ = false;
    escaped_ = false;
    overflow_ = false;
  }

  const uint8_t *data() const { return data_; }
  size_t size() const { return frame_size_; }

 private:
  uint8_t data_[MAX_FRAME_SIZE]{};
  size_t size_{0};
  size_t frame_size_{0};
  bool in_frame_{false};
  bool escaped_{false};
  bool overflow_{false};
};

// Wire frame: 7E addr id flags cmd payload... crc_hi crc_lo 7E. Stuffing starts after addr.
inline size_t encode_frame(const uint8_t *body, size_t length, uint8_t *out, size_t capacity) {
  if (length == 0)
    return 0;
  const uint16_t crc = crc16(body, length);
  size_t size = 0;
  bool ok = true;
  auto put = [&](uint8_t byte) {
    if (size < capacity)
      out[size] = byte;
    else
      ok = false;
    ++size;
  };
  put(0x7e);
  put(body[0]);
  auto put_stuffed = [&](uint8_t byte) {
    if (byte == 0x7e || byte == 0x7d) {
      put(0x7d);
      put(byte ^ 0x20);
    } else {
      put(byte);
    }
  };
  for (size_t i = 1; i < length; ++i)
    put_stuffed(body[i]);
  put_stuffed(static_cast<uint8_t>(crc >> 8));
  put_stuffed(static_cast<uint8_t>(crc));
  put(0x7e);
  return ok ? size : 0;
}

inline void put_float_be(float value, uint8_t *out) {
  uint32_t bits;
  static_assert(sizeof(bits) == sizeof(value), "float must be 32 bit");
  std::memcpy(&bits, &value, sizeof(bits));
  out[0] = static_cast<uint8_t>(bits >> 24);
  out[1] = static_cast<uint8_t>(bits >> 16);
  out[2] = static_cast<uint8_t>(bits >> 8);
  out[3] = static_cast<uint8_t>(bits);
}

}  // namespace biomax_protocol

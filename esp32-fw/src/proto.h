// Frame encoding and decoding for the Atari link. See PROTOCOL.md.
// Everything multi-byte is big-endian; the ESP32 is little-endian, so all
// integers go through the Writer / rd16 / rd32 helpers, never memcpy.
#pragma once
#include <stddef.h>
#include <stdint.h>

namespace proto {

constexpr size_t kMaxFrame = 2048;
constexpr size_t kHeader = 6;
constexpr size_t kTrailer = 2;
constexpr size_t kMaxPayload = kMaxFrame - kHeader - kTrailer;
constexpr uint8_t kVersion = 3;   // PROTOCOL.md: 3 has 39-byte AIRCRAFT2 records

enum Type : uint8_t {
  AIRCRAFT = 0x01,
  STATUS = 0x02,
  HELLO = 0x03,
  SCAN_RESULT = 0x04,
  WIFI_RESULT = 0x05,
  CONFIG = 0x06,
  AIRCRAFT2 = 0x07,
  ROUTE = 0x08,
  BAUD = 0x09,
  MAPLIST = 0x0A,
  MAPDATA = 0x0B,
  CMD_HELLO = 0x80,
  CMD_SCAN = 0x81,
  CMD_CONNECT = 0x82,
  CMD_SETCENTER = 0x83,
  CMD_GETCONFIG = 0x84,
  CMD_FORGET = 0x85,
  CMD_SETAREA = 0x86,
  CMD_ROUTE = 0x87,
  CMD_FILTER = 0x88,
  CMD_SETBAUD = 0x89,
  CMD_MAPLIST = 0x8A,
  CMD_GETMAP = 0x8B,
};

// CRC-16/CCITT-FALSE: poly 0x1021, init 0xFFFF, no reflection, no xorout.
uint16_t crc16(const uint8_t* p, size_t n, uint16_t crc = 0xFFFF);

inline uint16_t rd16(const uint8_t* p) { return (uint16_t)(p[0] << 8 | p[1]); }
inline uint32_t rd32(const uint8_t* p) {
  return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

// Builds one frame in a caller-owned buffer of kMaxFrame bytes. Writes past
// kMaxPayload are dropped and set overflow(), so a bug truncates a frame
// instead of corrupting memory.
class Writer {
 public:
  Writer(uint8_t* buf, uint8_t type);
  void u8(uint8_t v);
  void i8(int8_t v) { u8((uint8_t)v); }
  void u16(uint16_t v);
  void i16(int16_t v) { u16((uint16_t)v); }
  void u32(uint32_t v);
  void i32(int32_t v) { u32((uint32_t)v); }
  void bytes(const void* p, size_t n);
  // ASCII field of fixed width: truncated or padded with spaces.
  void padded(const char* s, size_t width);
  size_t payloadLen() const { return len_; }
  bool overflow() const { return overflow_; }
  // Fills in length and CRC; returns the total frame size.
  size_t finish();

 private:
  uint8_t* buf_;
  size_t len_ = 0;
  bool overflow_ = false;
};

// Incremental receiver with the PROTOCOL.md resync rule: on bad magic,
// version, length or CRC, drop one byte and rescan.
class Parser {
 public:
  void feed(uint8_t b, uint32_t nowMs);
  // Drops a stale partial frame one byte at a time, so a lost byte cannot
  // leave the parser waiting on a length that never arrives.
  void poll(uint32_t nowMs);
  // True when a complete, valid frame sits at the front of the buffer.
  bool next();
  uint8_t type() const { return buf_[3]; }
  uint16_t payloadLen() const { return rd16(buf_ + 4); }
  const uint8_t* payload() const { return buf_ + kHeader; }
  // Removes the frame returned by next().
  void consume();
  // Bytes dropped while resyncing (not frames consumed), ever
  uint32_t skipped() const { return skipped_; }

  static constexpr uint32_t kStaleMs = 500;

 private:
  void drop(size_t n);
  void skip() { drop(1); skipped_++; }
  uint32_t skipped_ = 0;
  uint8_t buf_[kMaxFrame];
  size_t len_ = 0;
  size_t frameLen_ = 0;
  uint32_t lastMs_ = 0;
};

}  // namespace proto

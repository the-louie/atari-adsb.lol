#include "proto.h"

#include <string.h>

namespace proto {

uint16_t crc16(const uint8_t* p, size_t n, uint16_t crc) {
  while (n--) {
    crc ^= (uint16_t)(*p++) << 8;
    for (int i = 0; i < 8; i++) crc = crc & 0x8000 ? (crc << 1) ^ 0x1021 : crc << 1;
  }
  return crc;
}

Writer::Writer(uint8_t* buf, uint8_t type) : buf_(buf) {
  buf_[0] = 'A';
  buf_[1] = 'D';
  buf_[2] = kVersion;
  buf_[3] = type;
}

void Writer::u8(uint8_t v) {
  if (len_ >= kMaxPayload) {
    overflow_ = true;
    return;
  }
  buf_[kHeader + len_++] = v;
}

void Writer::u16(uint16_t v) {
  u8(v >> 8);
  u8(v);
}

void Writer::u32(uint32_t v) {
  u16(v >> 16);
  u16(v);
}

void Writer::bytes(const void* p, size_t n) {
  const uint8_t* b = (const uint8_t*)p;
  while (n--) u8(*b++);
}

void Writer::padded(const char* s, size_t width) {
  size_t i = 0;
  for (; s && s[i] && i < width; i++) u8((uint8_t)s[i]);
  for (; i < width; i++) u8(' ');
}

size_t Writer::finish() {
  buf_[4] = len_ >> 8;
  buf_[5] = len_;
  uint16_t crc = crc16(buf_ + 3, 3 + len_);
  buf_[kHeader + len_] = crc >> 8;
  buf_[kHeader + len_ + 1] = crc;
  return kHeader + len_ + kTrailer;
}

void Parser::drop(size_t n) {
  if (n >= len_) {
    len_ = 0;
    return;
  }
  memmove(buf_, buf_ + n, len_ - n);
  len_ -= n;
}

void Parser::feed(uint8_t b, uint32_t nowMs) {
  // next() runs after every byte, so a full buffer cannot hold a valid frame.
  if (len_ == kMaxFrame) skip();
  buf_[len_++] = b;
  lastMs_ = nowMs;
}

void Parser::poll(uint32_t nowMs) {
  if (len_ && nowMs - lastMs_ > kStaleMs) skip();
}

bool Parser::next() {
  for (;;) {
    if (len_ >= 1 && buf_[0] != 'A') { skip(); continue; }
    if (len_ >= 2 && buf_[1] != 'D') { skip(); continue; }
    if (len_ >= 3 && buf_[2] != kVersion) { skip(); continue; }
    if (len_ < kHeader) return false;
    size_t total = kHeader + rd16(buf_ + 4) + kTrailer;
    if (total > kMaxFrame) { skip(); continue; }
    if (len_ < total) return false;
    if (crc16(buf_ + 3, total - 3 - kTrailer) != rd16(buf_ + total - kTrailer)) {
      skip();
      continue;
    }
    frameLen_ = total;
    return true;
  }
}

void Parser::consume() {
  drop(frameLen_);
  frameLen_ = 0;
}

}  // namespace proto

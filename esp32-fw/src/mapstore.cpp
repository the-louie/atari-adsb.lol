#include "mapstore.h"

#include <string.h>

uint32_t crc32Update(uint32_t crc, const uint8_t* p, size_t n) {
  static uint32_t table[256];
  if (!table[1])
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t c = i;
      for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
  crc = ~crc;
  while (n--) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

bool mapTrailerName(const uint8_t* tail, size_t n, char* out) {
  for (size_t i = 0; i + 5 <= n; i++)
    if (!memcmp(tail + i, "NAME", 4) && tail[i + 4] <= 40 && i + 5 + tail[i + 4] == n) {
      memcpy(out, tail + i + 5, tail[i + 4]);
      out[tail[i + 4]] = 0;
      return true;
    }
  return false;
}

bool MapIndex::add(const MapEntry& e) {
  if (!e_ && !(e_ = new MapEntry[kMaxMaps])) return false;
  if (n_ == kMaxMaps) return false;
  e_[n_++] = e;
  return true;
}

void MapIndex::sort() {
  for (int i = 1; i < n_; i++)   // insertion sort: a few hundred at most, once
    for (int k = i; k > 0 && strcmp(e_[k - 1].name, e_[k].name) > 0; k--) {
      MapEntry t = e_[k];
      e_[k] = e_[k - 1];
      e_[k - 1] = t;
    }
}

size_t MapIndex::buildList(uint8_t* buf, uint16_t first) const {
  proto::Writer w(buf, proto::MAPLIST);
  int n = first < n_ ? n_ - first : 0;
  if (n > kMapListMax) n = kMapListMax;
  w.u16(n_);
  w.u16(first);
  w.u8(n);
  for (int i = first; i < first + n; i++) {
    size_t len = strlen(e_[i].name);
    w.u16(i);
    w.u32(e_[i].size);
    w.u32(e_[i].crc);
    w.u8(len);
    w.bytes(e_[i].name, len);
  }
  return w.finish();
}

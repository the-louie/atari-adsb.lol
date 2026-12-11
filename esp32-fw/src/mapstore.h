// The map store (PROTOCOL.md CMD_MAPLIST, CMD_GETMAP): .MAP files on
// LittleFS, listed by name with size and CRC-32, served a window at a
// time. Pure C++ (host-tested); main.cpp does the file system.
#pragma once
#include <stddef.h>
#include <stdint.h>

#include "proto.h"

constexpr int kMaxMaps = 256;
constexpr int kMapListMax = 16;     // entries per MAPLIST frame
constexpr uint32_t kMapWindow = 4096;
constexpr uint32_t kMapDataMax = 1024;

struct MapEntry {
  char name[41];    // the NAME trailer, else the file name
  char path[40];    // on the file system
  uint32_t size = 0, crc = 0;
};

// zlib's CRC-32, continued from crc (0 to start)
uint32_t crc32Update(uint32_t crc, const uint8_t* p, size_t n);

// The NAME trailer's text from a file's last bytes (PROTOCOL.md); false
// when there is none
bool mapTrailerName(const uint8_t* tail, size_t n, char* out /* 41 */);

class MapIndex {
 public:
  void clear() { n_ = 0; }
  bool add(const MapEntry& e);   // false when full
  void sort();                   // by name: ids are positions after this
  int count() const { return n_; }
  const MapEntry* get(int id) const { return id >= 0 && id < n_ ? &e_[id] : nullptr; }
  // One MAPLIST frame from `first` on, into buf (kMaxFrame); returns its size
  size_t buildList(uint8_t* buf, uint16_t first) const;

 private:
  MapEntry* e_ = nullptr;   // kMaxMaps entries on the heap once the first is added:
  int n_ = 0;               // the ESP32's static RAM has no room for them
};

// MAPDATA frames for a window already read into data: calls emit(frame,
// size) for each 1 KB piece, in order
template <class Emit>
void mapWindowFrames(uint8_t* buf, uint16_t id, uint32_t offset, const uint8_t* data, size_t n, Emit emit) {
  for (size_t i = 0; i < n; i += kMapDataMax) {
    size_t k = n - i < kMapDataMax ? n - i : kMapDataMax;
    proto::Writer w(buf, proto::MAPDATA);
    w.u16(id);
    w.u32(offset + i);
    w.bytes(data + i, k);
    emit(buf, w.finish());
  }
}

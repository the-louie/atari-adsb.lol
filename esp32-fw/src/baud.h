// CMD_SETBAUD (PROTOCOL.md): the link rate the Atari asked for, and the
// way back to 19200 when the two sides lose each other. Pure C++,
// host-tested; main.cpp does the UART.
#pragma once
#include <stdint.h>

class BaudGuard {
 public:
  static constexpr uint32_t kDefault = 19200;
  static constexpr uint32_t kConfirmMs = 2000;   // a frame must follow a switch
  static constexpr uint32_t kJunk = 16;           // bytes of garbage without a frame

  uint32_t rate() const { return rate_; }
  // The rate to answer CMD_SETBAUD with: `want` when supported, else 0.
  // The caller answers at the old rate, then switches and calls switched().
  static uint32_t accept(uint32_t want);
  void switched(uint32_t rate, uint32_t nowMs, uint32_t skipped);
  // A valid frame arrived; skipped: the parser's count so far
  void frame(uint32_t skipped);
  // True when the caller must go back to kDefault (rate() is then kDefault):
  // no frame within kConfirmMs of a switch, or kJunk bytes of garbage at a
  // faster rate (the Atari restarted and probes at 19200).
  bool poll(uint32_t nowMs, uint32_t skipped);

 private:
  uint32_t rate_ = kDefault;
  bool pending_ = false;
  uint32_t since_ = 0, skippedMark_ = 0;
};

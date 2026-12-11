#include "baud.h"

uint32_t BaudGuard::accept(uint32_t want) {
  return want == 19200 || want == 38400 || want == 57600 || want == 115200 ? want : 0;
}

void BaudGuard::switched(uint32_t rate, uint32_t nowMs, uint32_t skipped) {
  rate_ = rate;
  pending_ = rate != kDefault;
  since_ = nowMs;
  skippedMark_ = skipped;
}

void BaudGuard::frame(uint32_t skipped) {
  pending_ = false;
  skippedMark_ = skipped;
}

bool BaudGuard::poll(uint32_t nowMs, uint32_t skipped) {
  if (rate_ == kDefault) return false;
  if ((pending_ && nowMs - since_ > kConfirmMs) || skipped - skippedMark_ >= kJunk) {
    rate_ = kDefault;
    pending_ = false;
    skippedMark_ = skipped;
    return true;
  }
  return false;
}

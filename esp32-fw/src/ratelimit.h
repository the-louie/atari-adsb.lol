// Every request to one host goes through a RateGate (user, 2026-09-30:
// never get throttled; if it happens anyway, stop at once and wait).
// Requests are a gap apart: an early one waits its turn, or is refused
// when it may not wait that long. A 429 shuts the gate for backoff(n)
// times the pause asked (Retry-After) or expected, n the 429s in a row,
// and widens the gap alike; each request answered takes one off n.
// backoff: 1x, then towards 5x, levelling off: 1 + 4 * (1 - e^-((n-1)/2)).
// Pure C++, host-tested; esp32sim's RateGate is the same.
#pragma once
#include <stdint.h>

// The back-off factor for n 429s in a row, in hundredths (esp32sim's
// BACKOFF_100); beyond the table 5x
inline uint32_t backoff100(uint32_t n) {
  static const uint16_t t[] = {100, 257, 353, 411, 446, 467, 480, 488, 493, 496, 497, 498};
  if (n == 0) return 100;
  return n <= sizeof t / sizeof t[0] ? t[n - 1] : 500;
}

class RateGate {
 public:
  explicit RateGate(uint32_t gapMs) : gap_(gapMs) {}
  uint32_t gapMs() const { return gap_ * backoff100(strikes_) / 100; }
  uint32_t strikes() const { return strikes_; }
  // ms until a request may go; 0: now
  uint32_t waitMs(uint32_t now) const {
    return used_ && (int32_t)(next_ - now) > 0 ? next_ - now : 0;
  }
  // Takes the next slot (call when the request goes out)
  void take(uint32_t now) {
    next_ = (waitMs(now) ? next_ : now) + gapMs();
    used_ = true;
  }
  // The request was answered: one strike less
  void worked() {
    if (strikes_) strikes_--;
  }
  // A 429: nothing for backoff(n) * expectedMs; returns that pause
  uint32_t throttled(uint32_t now, uint32_t expectedMs) {
    strikes_++;
    uint32_t pause = expectedMs / 100 * backoff100(strikes_);
    if (!used_ || (int32_t)(now + pause - next_) > 0) next_ = now + pause;
    used_ = true;
    return pause;
  }

 private:
  uint32_t gap_, next_ = 0, strikes_ = 0;
  bool used_ = false;
};

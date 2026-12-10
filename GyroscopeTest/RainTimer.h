#pragma once
#include <stdint.h>

class RainTimer {
 public:
  unsigned update(bool wet, uint32_t now) {
    uint32_t step = now - last;
    if (step > 3000) reset();
    if (wet) {
      if (wasWet && elapsed < 120000) {
        elapsed += step;
        if (elapsed > 120000) elapsed = 120000;
      }
      dryCount = 0;
    } else if (++dryCount >= 3) {
      reset();
    }
    wasWet = wet;
    last = now;
    return elapsed / 1000;
  }

 private:
  void reset() { elapsed = 0; dryCount = 0; wasWet = false; }
  uint32_t elapsed = 0, last = 0;
  unsigned dryCount = 0;
  bool wasWet = false;
};

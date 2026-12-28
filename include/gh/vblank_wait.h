#pragma once

#include <cstdint>
#include <thread>

namespace gh::render {
// Only the tail of the configured spin window. Keep the normal timer for
// the rest of the frame and never spin past the original guest deadline.
template <class Clock, class Running>
inline void finish_vblank_wait(uint64_t due, uint64_t ticks_per_second, Clock now, Running running) {
  const uint64_t margin = ticks_per_second / 4000;  // 250 us, 1.5% of one core at 60 Hz
  while (running()) {
    const uint64_t tick = now();
    if (tick >= due) break;
    if (due - tick > margin) {
      std::this_thread::yield();
    } else {
#if defined(__x86_64__) || defined(__i386__)
      __builtin_ia32_pause();
#else
      std::this_thread::yield();
#endif
    }
  }
}
}  // namespace gh::render

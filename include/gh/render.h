#pragma once

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace gh::render {
// Only the startup screen sets the mode, before launching any game threads.
enum class Mode : unsigned { rhythm, stage, performance, original };
struct Preset {
  const char* id;
  const char* label;
  const char* filter;
  const char* detail;
  unsigned width, height;
  bool fsr, full_scene;
};
inline constexpr Preset presets[] = {
    {"rhythm", "Rhythm", "FSR 2x", "Recommended for steady note timing.", 2560, 1440, true, false},
    {"stage", "Stage 60", "FSR 2x", "Smoother band motion. Higher load.", 2560, 1440, true, true},
    {"performance", "Performance", "FSR 1.5x", "Lower graphics load for busy venues.", 1920, 1080, true, false},
    {"original", "Original", "Bilinear", "Original scaling and stage effects.", 1920, 1080, false, false},
};
inline constexpr unsigned count = sizeof(presets) / sizeof(presets[0]);
inline Mode mode = Mode::rhythm;
constexpr const Preset& preset(Mode which) { return presets[static_cast<unsigned>(which)]; }
inline const Preset& selected() { return preset(mode); }

// The Xenos timer has no PS5 display backend. Use the selected Vulkan mode's
// fractional cadence when it matches the requested rate or its multiple.
inline std::atomic<uint32_t> refresh_millihz{};
constexpr double match_rate(double hz, uint32_t mhz) {
  if (hz < 1 || hz > 1000 || !mhz) return 0;
  const unsigned divisor = unsigned(double(mhz) / (hz * 1000) + 0.5);
  if (!divisor || divisor > 4) return 0;
  const double rate = double(mhz) / (1000 * divisor);
  return rate >= hz * 0.995 && rate <= hz * 1.005 ? rate : 0;
}

inline uint64_t micros() {
  return std::chrono::duration_cast<std::chrono::microseconds>(
             std::chrono::steady_clock::now().time_since_epoch()).count();
}
// Six longest intervals out of each complete 600-frame window. Sample once
// a second at 60 Hz, without allocating, sorting the whole ring or logging.
// A new sequence starts on the first present after a pause or song change.
struct FrameWindow {
  static constexpr unsigned size = 600, stride = 60, tail = size / 100;
  std::array<uint64_t, size> intervals{};
  unsigned next = 0, used = 0;

  void reset() { next = used = 0; }
  uint64_t push(uint64_t gap) {
    intervals[next] = gap;
    if (++next == size) next = 0;
    if (used < size) ++used;
    if (used != size || next % stride) return 0;
    std::array<uint64_t, tail> slow{};
    for (const auto interval : intervals) {
      if (interval <= slow.back()) continue;
      unsigned i = tail - 1;
      while (i && slow[i - 1] < interval) {
        slow[i] = slow[i - 1];
        --i;
      }
      slow[i] = interval;
    }
    uint64_t total = 0;
    for (const auto interval : slow) total += interval;
    return total;
  }
  static double fps(uint64_t total) {
    return total ? 1e6 * tail / double(total) : 0.0;
  }
};

struct Stats {
  std::atomic<bool> active{}, playing{};
  std::atomic<uint64_t> last{}, longest{}, slowest_compile{}, last_compile{};
  std::atomic<unsigned> presents{}, gaps{}, gaps_with_compile{}, skipped{}, misses{}, slow_compiles{};
  std::atomic<uint64_t> worst_six{}, last_six{}, longest_wait{}, total_wait{};
  std::atomic<unsigned> parallel{}, batches{}, failed{};

  static void maximum(std::atomic<uint64_t>& maximum, uint64_t n) {
    auto old = maximum.load(std::memory_order_relaxed);
    while (old < n && !maximum.compare_exchange_weak(old, n, std::memory_order_relaxed)) {}
  }
  // Keep the render thread out of the logger and the file system.
  void start() {
    active = false;
    last = longest = slowest_compile = last_compile = 0;
    presents = gaps = gaps_with_compile = skipped = misses = slow_compiles = 0;
    worst_six = last_six = longest_wait = total_wait = 0;
    parallel = batches = failed = 0;
    active = true;
  }
  void activity(bool live) {
    playing.store(live, std::memory_order_relaxed);
    if (!live) last.store(0, std::memory_order_relaxed);
  }
  bool during_play() const { return playing.load(std::memory_order_relaxed); }
  // The presenter owns the ring. Game and compiler threads touch atomics only.
  void present(uint64_t now, FrameWindow& window) {
    if (!active.load(std::memory_order_relaxed) || !during_play()) return;
    ++presents;
    const auto previous = last.exchange(now, std::memory_order_relaxed);
    if (!previous || previous >= now) {
      window.reset();
      return;
    }
    const auto gap = now - previous;
    if (const auto six = window.push(gap)) {
      last_six = six;
      maximum(worst_six, six);
    }
    if (gap > 25000) {
      ++gaps;
      const auto finished = last_compile.load(std::memory_order_relaxed);
      if (finished > previous && finished <= now) ++gaps_with_compile;
    }
    maximum(longest, gap);
  }
  void skip() {
    if (active.load(std::memory_order_relaxed) && during_play()) ++skipped;
  }
  void compiled(uint64_t started, uint64_t finished) {
    if (!active.load(std::memory_order_relaxed) || !during_play()) return;
    const auto us = finished - started;
    maximum(last_compile, finished);
    ++misses;
    if (us > 4000) ++slow_compiles;
    maximum(slowest_compile, us);
  }
  void joined(unsigned jobs, uint64_t us) {
    if (!active.load(std::memory_order_relaxed) || !during_play()) return;
    parallel += jobs;
    ++batches;
    total_wait += us;
    maximum(longest_wait, us);
  }
};
inline Stats stats;
}  // namespace gh::render

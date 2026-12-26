#pragma once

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
struct Stats {
  std::atomic<bool> active{}, playing{};
  std::atomic<uint64_t> last{}, longest{}, slowest_compile{}, last_compile{};
  std::atomic<unsigned> presents{}, gaps{}, gaps_with_compile{}, skipped{}, misses{}, slow_compiles{};

  static void maximum(std::atomic<uint64_t>& maximum, uint64_t n) {
    auto old = maximum.load(std::memory_order_relaxed);
    while (old < n && !maximum.compare_exchange_weak(old, n, std::memory_order_relaxed)) {}
  }
  // Keep the render thread out of the logger and the file system.
  void start() {
    active = false;
    last = longest = slowest_compile = last_compile = 0;
    presents = gaps = gaps_with_compile = skipped = misses = slow_compiles = 0;
    active = true;
  }
  void activity(bool live) {
    playing.store(live, std::memory_order_relaxed);
    if (!live) last.store(0, std::memory_order_relaxed);
  }
  bool during_play() const { return playing.load(std::memory_order_relaxed); }
  void present(uint64_t now) {
    if (!active.load(std::memory_order_relaxed) || !during_play()) return;
    ++presents;
    const auto previous = last.exchange(now, std::memory_order_relaxed);
    if (!previous || previous >= now) return;
    const auto gap = now - previous;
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
    last_compile.store(finished, std::memory_order_relaxed);
    ++misses;
    if (us > 4000) ++slow_compiles;
    maximum(slowest_compile, us);
  }
};
inline Stats stats;
}  // namespace gh::render

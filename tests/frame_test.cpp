#include "gh/render.h"
#include "gh/vblank_wait.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <numeric>
#include <random>

int main() {
  using namespace gh::render;
  static_assert(match_rate(60, 59940) == 59.94);
  static_assert(match_rate(60, 119880) == 59.94);
  static_assert(match_rate(60, 120000) == 60);
  static_assert(match_rate(30, 59940) == 29.97);
  static_assert(match_rate(60, 50000) == 0);
  static_assert(match_rate(60, 0) == 0);
  static_assert(match_rate(0, 59940) == 0);
  assert(selected().fsr && !selected().full_scene && selected().width == 2560);
  assert(preset(Mode::stage).full_scene && preset(Mode::stage).height == 1440);
  assert(preset(Mode::performance).fsr && !preset(Mode::original).fsr);
  Stats s;
  FrameWindow history;
  auto present = [&](uint64_t now) { s.present(now, history); };
  present(500);
  s.start();
  present(1000);
  s.activity(true);
  present(2000);
  present(18683);
  s.compiled(31200, 37900);
  present(52049);
  s.skip();
  s.compiled(52400, 53634);
  s.activity(false);
  present(62049);
  s.compiled(62049, 82049);
  s.skip();
  s.activity(true);
  present(1200000); // time spent paused must not be counted
  assert(s.presents == 4 && s.skipped == 1 && s.gaps == 1 && s.longest == 33366);
  assert(s.gaps_with_compile == 1);
  assert(s.misses == 2 && s.slow_compiles == 1 && s.slowest_compile == 6700);
  s.joined(2, 420);
  s.joined(1, 173);
  assert(s.parallel == 3 && s.batches == 2 && s.longest_wait == 420 && s.total_wait == 593);
  s.compiled(2000, 7000);  // worker finishing out of order
  assert(s.last_compile == 53634);
  uint64_t now = 1200000;
  for (unsigned i = 0; i < 599; ++i) present(now += 16683);
  assert(!s.last_six);
  present(now += 33366);
  assert(s.last_six == 7 * 16683 && s.worst_six == s.last_six);
  for (unsigned i = 0; i < 600; ++i) present(now += 16683);
  assert(s.worst_six == 7 * 16683 && s.last_six == 6 * 16683);
  assert(FrameWindow::fps(s.last_six) > 59.9 && FrameWindow::fps(s.last_six) < 60.0);
  s.activity(false);
  s.activity(true);
  present(now += 50000000);
  assert(!history.used && s.longest == 33366);
  s.start();
  assert(!s.presents && !s.gaps && !s.skipped && !s.misses && !s.longest && !s.last);
  assert(!s.worst_six && !s.last_six && !s.total_wait && !s.parallel && !s.batches);

  // Cross-check the window and duplicate intervals against a full sort.
  std::mt19937 random(32);
  std::array<uint64_t, FrameWindow::size> reference{};
  for (unsigned i = 1; i <= 6000; ++i) {
    const auto dt = 16000 + random() % 800;
    reference[(i - 1) % reference.size()] = dt;
    const auto total = history.push(dt);
    if (i < reference.size() || i % 60) {
      assert(!total);
    } else {
      auto sorted = reference;
      std::sort(sorted.begin(), sorted.end());
      assert(total == std::accumulate(sorted.end() - 6, sorted.end(), uint64_t{}));
    }
  }
  // Existing 50 MHz deadlines are exact, even on a late wakeup or shutdown.
  uint64_t tick = 90000;
  finish_vblank_wait(100000, 50000000, [&] { return ++tick; }, [] { return true; });
  assert(tick == 100000);
  finish_vblank_wait(90000, 50000000, [&] { return ++tick; }, [] { return true; });
  assert(tick == 100001);
  finish_vblank_wait(200000, 50000000, [&] { return ++tick; }, [] { return false; });
  assert(tick == 100001);
}

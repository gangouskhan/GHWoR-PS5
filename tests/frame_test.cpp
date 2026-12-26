#include "gh/render.h"
#include <cassert>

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
  s.present(500);
  s.start();
  s.present(1000);
  s.activity(true);
  s.present(2000);
  s.present(18683);
  s.compiled(31200, 37900);
  s.present(52049);
  s.skip();
  s.compiled(52400, 53634);
  s.activity(false);
  s.present(62049);
  s.compiled(62049, 82049);
  s.skip();
  s.activity(true);
  s.present(1200000); // time spent paused must not be counted
  assert(s.presents == 4 && s.skipped == 1 && s.gaps == 1 && s.longest == 33366);
  assert(s.gaps_with_compile == 1);
  assert(s.misses == 2 && s.slow_compiles == 1 && s.slowest_compile == 6700);
  s.start();
  assert(!s.presents && !s.gaps && !s.skipped && !s.misses && !s.longest && !s.last);
}

// Exercise the PS5 runtime object directly with synthetic timespecs. Linux
// and Prospero use different numeric IDs for their monotonic clocks.
#include <rex/chrono.h>
#include <cassert>
#include <ctime>

static timespec sample{};
static long spacing;
extern "C" int __wrap_clock_getres(clockid_t, timespec* out) {
  *out = {0, spacing};
  return 0;
}
extern "C" int __wrap_clock_gettime(clockid_t, timespec* out) {
  *out = sample;
  return 0;
}
int main() {
  for (const long resolution : {1, 10, 41, 100, 1000}) {
    spacing = resolution;
    const auto hz = rex::Clock::GetHostTickFrequency();
    assert(hz == 1'000'000'000);
    sample = {19, 998'000'000};
    const auto start = rex::Clock::GetHostTickCount();
    sample = {20, 8'000'000};
    assert(rex::Clock::GetHostTickCount() - start == hz / 100);
    sample = {20, 998'000'000};
    assert(rex::Clock::GetHostTickCount() - start == hz);
  }
}

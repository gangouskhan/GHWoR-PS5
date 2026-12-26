// Run the platform's real pthread wrapper against its Linux stand-in for
// direct memory. No game, GPU, console connection or SDK binaries are needed.
#include <array>
#include <atomic>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <pthread.h>
#include <unistd.h>
extern "C" {
#include "host_kernel.h"
void ps5_thread_stacks(unsigned*, unsigned*);
int __real_pthread_attr_setstack(pthread_attr_t*, void*, size_t);
}

namespace {
constexpr size_t mib = 1024 * 1024;
std::atomic<bool> reject_stack{false};
void* check_stack(void* parameter) {
  pthread_attr_t actual;
  assert(pthread_getattr_np(pthread_self(), &actual) == 0);
  size_t bytes = 0;
  assert(pthread_attr_getstacksize(&actual, &bytes) == 0);
  assert(bytes >= *static_cast<size_t*>(parameter));
  pthread_attr_destroy(&actual);
  return parameter;
}

int start(pthread_t& thread, size_t& requested) {
  pthread_attr_t attr;
  assert(pthread_attr_init(&attr) == 0);
  assert(pthread_attr_setstacksize(&attr, requested) == 0);
  const int result = pthread_create(&thread, &attr, check_stack, &requested);
  pthread_attr_destroy(&attr);
  return result;
}
}  // namespace

extern "C" int __wrap_pthread_attr_setstack(pthread_attr_t* attr, void* addr, size_t bytes) {
  if (reject_stack.exchange(false)) return EINVAL;
  return __real_pthread_attr_setstack(attr, addr, bytes);
}

int main() {
  // Leave a small stack cached, then request game and graphics stacks together.
  size_t small = 64 * 1024;
  pthread_t warm;
  assert(start(warm, small) == 0 && pthread_join(warm, nullptr) == 0);
  const auto cached_count = host_direct_allocations();
  unsigned live, cached;
  ps5_thread_stacks(&live, &cached);
  assert(!live && cached == 1 && cached_count == 1);
  std::array<pthread_t, 18> threads{};
  std::array<size_t, 18> sizes;
  sizes.fill(16 * mib);
  sizes[0] = sizes[1] = 4 * mib;
  for (size_t i = 0; i < threads.size(); ++i)
    assert(start(threads[i], sizes[i]) == 0);
  ps5_thread_stacks(&live, &cached);
  assert(live == threads.size() && cached == 1);
  assert(host_direct_allocations() == cached_count + int(threads.size()));
  for (size_t i = 0; i < threads.size(); ++i) {
    void* result = nullptr;
    assert(pthread_join(threads[i], &result) == 0 && result == &sizes[i]);
  }
  assert(host_direct_allocations() == cached_count);
  // A rejected placement must not start a thread with the tiny default stack.
  reject_stack = true;
  assert(start(warm, sizes[0]) == EINVAL && host_direct_allocations() == cached_count);
  // The system-stack fallback must still honor the full request.
  host_fail(HOST_CALL_ALLOCATE, -1);
  assert(start(warm, sizes[2]) == 0 && pthread_join(warm, nullptr) == 0);
  host_fail(HOST_CALL_NONE, 0);
  ps5_thread_stacks(&live, &cached);
  assert(!live && cached == 1 && host_direct_allocations() == cached_count);
  std::puts("PS5 direct stacks, 16 game and 2 pipeline workers, fallback and cleanup passed.");
}

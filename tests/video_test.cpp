// Link with the real video_ps5.cpp on the host. Only the console ABI is mocked.
#include "gh/video.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(test) do { if (!(test)) { \
  fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); abort(); \
} } while (false)

namespace {
using gh::Video;
enum Failure { None, Open, Allocate, Map, Queue, AddEvent, Rate, Register, Submit, Status, Stalled };
Failure fail;
constexpr int kFailure = -101;
constexpr size_t kStride = 10u << 20;
alignas(64) uint8_t pool[2 * kStride];
bool opened, allocated, mapped, registered, queue, listening;
int last_index, waits, polls, submissions;
int64_t submitted;
uint64_t now;

void check_closed() {
  CHECK(!opened && !allocated && !mapped && !registered && !queue && !listening);
}

// Independent single-pixel reference based on the public 128x128 layout.
unsigned offset(unsigned x, unsigned y) {
  const unsigned tile = (y / 128) * 15 + x / 128;
  return (tile << 14) | (x & 3) | ((y & 7) << 2) | ((x & 4) << 3) |
         (((x ^ y) & 24) << 3) | (((x >> 6 ^ y >> 5) & 1) << 8) |
         (((x >> 5 ^ y >> 6) & 1) << 9) | ((y & 8) << 7) |
         ((x & 16) << 7) | ((y & 64) << 6) | ((x & 64) << 7);
}
}  // namespace

extern "C" {
int sceSystemServiceHideSplashScreen() { return 0; }
int sceVideoOutOpen(int user, int bus, int index, const void* param) {
  CHECK(!opened && user == 0xff && !bus && !index && !param);
  if (fail == Open) return kFailure;
  opened = true;
  last_index = -1;
  waits = polls = submissions = 0;
  submitted = 0;
  return 0;  // Zero is a valid handle.
}
int sceVideoOutClose(int) {
  CHECK(opened && !listening);
  opened = registered = false;
  return 0;
}
int sceKernelAllocateMainDirectMemory(size_t bytes, size_t align, int type, intptr_t* off) {
  CHECK(opened && bytes == sizeof(pool) && align == 0x200000 && type == 3);
  if (fail == Allocate) return kFailure;
  *off = 0;  // Physical offset zero also needs releasing.
  allocated = true;
  return 0;
}
int sceKernelMapDirectMemory(void** dst, size_t bytes, int prot, int, intptr_t, size_t) {
  CHECK(allocated && bytes == sizeof(pool) && prot == 0x33);
  if (fail == Map) return kFailure;
  *dst = pool;
  mapped = true;
  return 0;
}
int sceKernelMunmap(void* p, size_t n) {
  CHECK(mapped && !opened && p == pool && n == sizeof(pool));
  mapped = false;
  return 0;
}
int sceKernelReleaseDirectMemory(intptr_t off, size_t n) {
  CHECK(allocated && !mapped && off == 0 && n == sizeof(pool));
  allocated = false;
  return 0;
}
int sceKernelCreateEqueue(void** out, const char*) {
  if (fail == Queue) return kFailure;
  *out = &queue;
  queue = true;
  return 0;
}
int sceKernelDeleteEqueue(void*) {
  CHECK(queue && !listening);
  queue = false;
  return 0;
}
int sceVideoOutAddFlipEvent(void*, int, void*) {
  CHECK(queue);
  if (fail == AddEvent) return kFailure;
  listening = true;
  return 0;
}
int sceVideoOutDeleteFlipEvent(void*, int) {
  CHECK(listening);
  listening = false;
  return 0;
}
int sceVideoOutSetFlipRate(int, int rate) {
  CHECK(opened && rate == 0);
  return fail == Rate ? kFailure : 0;
}
void sceVideoOutSetBufferAttribute2(void* attr, uint64_t format, uint32_t mode, uint32_t w,
                                   uint32_t h, uint64_t, uint32_t, uint64_t) {
  CHECK(format == 0x8000000022000000ULL && mode == 0 && w == 1920 && h == 1080);
  memset(attr, 0xf0, 80);
}
int sceVideoOutRegisterBuffers2(int, int, int, void* buffers, int n, void* attr, int, void*) {
  CHECK(mapped && n == 2 && *static_cast<uint8_t*>(attr) == 0xf0);
  void* memory[8];
  memcpy(memory, buffers, sizeof(memory));
  CHECK(memory[0] == pool && memory[4] == pool + kStride);
  if (fail == Register) return kFailure;
  registered = true;
  return 0;
}
int sceVideoOutUnregisterBuffers(int, int) {
  CHECK(registered);
  registered = false;
  return 0;
}
int sceVideoOutSubmitFlip(int, int index, uint32_t mode, int64_t tag) {
  CHECK(registered && mode == 1 && tag == submitted + 1 && index == (submitted % 2));
  if (fail == Submit) return kFailure;
  submitted = tag;
  last_index = index;
  ++submissions;
  polls = 0;
  return 0;
}
int sceKernelWaitEqueue(void*, void*, int, int* count, unsigned* timeout) {
  CHECK(listening && timeout && *timeout > 0);
  ++waits;
  *count = 1;  // Signal a stale event before the frame reaches the screen.
  return 0;
}
int sceVideoOutGetFlipStatus(int, void* status) {
  if (fail == Status) return kFailure;
  const bool pending = (++polls == 1 || fail == Stalled);
  static_cast<int64_t*>(status)[3] = submitted - int(pending);
  return 0;
}
uint64_t sceKernelGetProcessTime() { return now; }
int sceKernelUsleep(unsigned usec) { now += usec; return 0; }
}  // extern "C"

int main() {
  const Failure init_failures[] = {Open, Allocate, Map, Rate, Register};
  for (Failure f : init_failures) {
    fail = f;
    Video v;
    CHECK(v.open() == kFailure && v.pixels() == nullptr);
    CHECK(v.present() == -ENODEV);
    check_closed();
  }
  const Failure event_failures[] = {Queue, AddEvent};
  for (Failure f : event_failures) {
    fail = f;
    Video v;
    CHECK(v.open() == 0 && v.present() == 0 && polls >= 2 && waits == 0);
  }
  check_closed();

  fail = None;
  Video v, other;
  CHECK(v.open() == 0 && v.open() == 0 && other.open() == -EBUSY);
  for (unsigned i = 0; i < Video::width * Video::height; ++i)
    v.pixels()[i] = 0xff000000u | i;
  CHECK(v.present() == 0 && polls == 2 && waits == 1 && last_index == 0);
  for (unsigned y = 0; y < Video::height; ++y) {
    for (unsigned x = 0; x < Video::width; ++x) {
      const unsigned i = y * Video::width + x;
      auto* p = pool + 4 * offset(x, y);
      CHECK(p[0] == (i >> 16) && p[1] == ((i >> 8) & 255) && p[2] == (i & 255) && p[3] == 255);
    }
  }
  v.pixels()[0] = 0xffff0000;
  CHECK(v.present() == 0 && last_index == 1 && pool[kStride] == 255 && pool[0] == 0);
  CHECK(v.present() == 0 && last_index == 0 && pool[0] == 255);
  fail = Submit;
  CHECK(v.present() == kFailure);
  fail = Status;
  CHECK(v.present() == kFailure);
  CHECK(v.present() == -EBUSY && submissions == 4);
  v.close();
  v.close();
  check_closed();

  fail = Stalled;
  CHECK(v.open() == 0);
  const uint64_t start = now;
  CHECK(v.present() == -ETIMEDOUT && now - start == 500000);
  CHECK(v.present() == -EBUSY && submissions == 1);
  v.close();
  check_closed();
  puts("PS5 display mock and tiled frame tests passed");
}

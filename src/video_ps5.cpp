#include "gh/video.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <tmmintrin.h>

// The homebrew SDK supplies link stubs. See docs/video.md for the public ABI
// references and the layout of the opaque VideoOut descriptors.
extern "C" {
int sceSystemServiceHideSplashScreen();
int sceVideoOutOpen(int, int, int, const void*);
int sceVideoOutClose(int);
int sceVideoOutSetFlipRate(int, int);
void sceVideoOutSetBufferAttribute2(void*, uint64_t, uint32_t, uint32_t, uint32_t,
                                   uint64_t, uint32_t, uint64_t);
int sceVideoOutRegisterBuffers2(int, int, int, void*, int, void*, int, void*);
int sceVideoOutUnregisterBuffers(int, int);
int sceVideoOutSubmitFlip(int, int, uint32_t, int64_t);
int sceVideoOutGetFlipStatus(int, void*);
int sceVideoOutAddFlipEvent(void*, int, void*);
int sceVideoOutDeleteFlipEvent(void*, int);
int sceKernelCreateEqueue(void**, const char*);
int sceKernelDeleteEqueue(void*);
int sceKernelWaitEqueue(void*, void*, int, int*, unsigned*);
int sceKernelAllocateMainDirectMemory(size_t, size_t, int, intptr_t*);
int sceKernelMapDirectMemory(void**, size_t, int, int, intptr_t, size_t);
int sceKernelMunmap(void*, size_t);
int sceKernelReleaseDirectMemory(intptr_t, size_t);
uint64_t sceKernelGetProcessTime();
int sceKernelUsleep(unsigned);
}

namespace gh {
namespace {
constexpr size_t kAlignment = 2u << 20;
constexpr size_t kTilePixels = 128 * 128;
constexpr size_t kFootprint = Video::width * ((Video::height + 127) & ~127) * sizeof(uint32_t);
constexpr size_t kStride = (kFootprint + kAlignment - 1) & ~(kAlignment - 1);
constexpr size_t kTotalBytes = 2 * kStride;
constexpr uint64_t kRgba8Srgb = 0x8000000022000000ULL;
constexpr int kWriteCombined = 3;
constexpr int kCpuGpuReadWrite = 0x33;
static_assert(Video::width % 128 == 0 && Video::height % 8 == 0);
bool display_in_use = false;

// VideoOut mode 0. Each bit of a tile coordinate toggles the indicated bits
// of the pixel index. A group of 4 columns by 8 rows is contiguous in memory.
struct TileOffsets {
  unsigned columns[Video::width / 4]{};
  unsigned rows[128 / 8]{};

  constexpr TileOffsets() {
    constexpr unsigned x_masks[] = {32, 64, 128 | 2048, 512, 256 | 8192};
    constexpr unsigned y_masks[] = {64 | 1024, 128, 256, 512 | 4096};
    for (unsigned group = 0; group < Video::width / 4; ++group) {
      columns[group] = (group / 32) * kTilePixels;
      for (unsigned i = 0; i < 5; ++i)
        if (group & (1u << i)) columns[group] ^= x_masks[i];
    }
    for (unsigned band = 0; band < 16; ++band) {
      for (unsigned i = 0; i < 4; ++i)
        if (band & (1u << i)) rows[band] ^= y_masks[i];
    }
  }
};
constexpr TileOffsets offsets;

__attribute__((target("ssse3")))
void tile_frame(uint32_t* dst, const uint32_t* src) {
  // Swap red and blue as the CPU canvas is BGRA and scanout expects RGBA.
  const __m128i order = _mm_setr_epi8(2, 1, 0, 3, 6, 5, 4, 7, 10, 9, 8, 11, 14, 13, 12, 15);
  for (int y = 0; y < Video::height; y += 8) {
    auto* base = dst + (y / 128) * 128 * Video::width;
    const unsigned row = offsets.rows[(y % 128) / 8];
    for (int x = 0; x < Video::width; x += 4) {
      auto* tile = reinterpret_cast<__m128i*>(base + (row ^ offsets.columns[x / 4]));
      for (int line = 0; line < 8; ++line) {
        const auto* p = reinterpret_cast<const __m128i*>(src + (y + line) * Video::width + x);
        _mm_stream_si128(tile + line, _mm_shuffle_epi8(_mm_loadu_si128(p), order));
      }
    }
  }
  _mm_sfence();  // Complete the write-combined stores before requesting the flip.
}
}  // namespace

int Video::open() noexcept {
  if (handle_ >= 0) return 0;
  if (display_in_use) return -EBUSY;

  sceSystemServiceHideSplashScreen();
  const int handle = sceVideoOutOpen(0xff, 0, 0, nullptr);
  if (handle < 0) return handle;
  display_in_use = true;
  handle_ = handle;
  const int rc = setup();
  if (rc) close();
  return rc;
}

int Video::setup() noexcept {
  canvas_ = static_cast<uint32_t*>(calloc(width * height, sizeof(uint32_t)));
  if (!canvas_) return -ENOMEM;
  intptr_t offset = 0;
  int rc = sceKernelAllocateMainDirectMemory(kTotalBytes, kAlignment, kWriteCombined, &offset);
  if (rc) return rc;
  physical_ = offset;
  void* region = nullptr;
  rc = sceKernelMapDirectMemory(&region, kTotalBytes, kCpuGpuReadWrite, 0, offset, kAlignment);
  if (rc) return rc;
  if (!region) return -ENOMEM;
  mapping_ = region;
  memset(mapping_, 0, kTotalBytes);

  void* queue = nullptr;
  if (sceKernelCreateEqueue(&queue, "ghwor-flip") == 0 && queue) {
    if (sceVideoOutAddFlipEvent(queue, handle_, nullptr) == 0)
      queue_ = queue;
    else
      sceKernelDeleteEqueue(queue);
  }
  rc = sceVideoOutSetFlipRate(handle_, 0);
  if (rc) return rc;
  struct Buffer {
    void* pixels;
    uint64_t reserved[3];
  };
  static_assert(sizeof(Buffer) == 32);
  Buffer buffers[] = {{region, {}}, {static_cast<uint8_t*>(region) + kStride, {}}};
  uint64_t attributes[10]{};
  sceVideoOutSetBufferAttribute2(attributes, kRgba8Srgb, 0, width, height, 0, 0, 0);
  rc = sceVideoOutRegisterBuffers2(handle_, 0, 0, buffers, 2, attributes, 0, nullptr);
  registered_ = (rc == 0);
  return rc;
}

int Video::wait_for_flip() noexcept {
  // Events are wakeups only. A stale event must never recycle a live buffer.
  const uint64_t started = sceKernelGetProcessTime();
  if (queue_) {
    uint64_t event[8]{};
    int count = 0;
    unsigned timeout_us = 20000;
    sceKernelWaitEqueue(queue_, event, 1, &count, &timeout_us);
  }
  for (;;) {
    int64_t status[16]{};
    const int rc = sceVideoOutGetFlipStatus(handle_, status);
    if (rc) return rc;
    if (status[3] == frame_) {
      pending_ = false;
      return 0;
    }
    if (sceKernelGetProcessTime() - started >= 500000) return -ETIMEDOUT;
    sceKernelUsleep(250);
  }
}

int Video::present() noexcept {
  if (!registered_) return -ENODEV;
  if (pending_) return -EBUSY;
  const int index = static_cast<int>(frame_ & 1);
  auto* buffer = static_cast<uint8_t*>(mapping_) + (index ? kStride : 0);
  tile_frame(reinterpret_cast<uint32_t*>(buffer), canvas_);
  const int rc = sceVideoOutSubmitFlip(handle_, index, 1, frame_ + 1);
  if (rc) return rc;
  ++frame_;
  pending_ = true;
  return wait_for_flip();
}

void Video::close() noexcept {
  if (handle_ < 0) return;
  if (pending_) wait_for_flip();
  if (queue_) {
    sceVideoOutDeleteFlipEvent(queue_, handle_);
    sceKernelDeleteEqueue(queue_);
    queue_ = nullptr;
  }
  if (registered_ && !pending_) sceVideoOutUnregisterBuffers(handle_, 0);
  sceVideoOutClose(handle_);
  if (mapping_) sceKernelMunmap(mapping_, kTotalBytes);
  if (physical_ >= 0) sceKernelReleaseDirectMemory(physical_, kTotalBytes);
  free(canvas_);
  handle_ = -1;
  canvas_ = nullptr;
  mapping_ = nullptr;
  physical_ = -1;
  pending_ = false;
  registered_ = false;
  frame_ = 0;
  display_in_use = false;
}

}  // namespace gh

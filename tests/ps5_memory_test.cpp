// Run the port's GuestAddressSpace and memory_prospero.cpp together. Only the
// console allocation calls are simulated, using sparse, process-local mappings.
#include <rex/kernel/heap.h>
#include <rex/kernel/runtime_settings.h>
#include <ps5platform/kernel.h>
#include <ps5platform/shm.h>

#include <bit>
#include <cstdio>
#include <cstdlib>
#include <sys/mman.h>
#include <unistd.h>

namespace rex::kernel {
RuntimeSettings& GetRuntimeSettings() {
  static RuntimeSettings settings;
  return settings;
}
}

namespace {
#define CHECK(condition) do { if (!(condition)) { \
  std::fprintf(stderr, "Memory test line %d failed: %s\n", __LINE__, #condition); \
  std::abort(); } } while (0)
constexpr size_t unit = 65536;
unsigned char* base;
size_t length;
int objects, aliases, fail_at;

void check_range(const void* where, size_t bytes) {
  const auto address = reinterpret_cast<uintptr_t>(where);
  const auto start = reinterpret_cast<uintptr_t>(base);
  CHECK(start && bytes && bytes <= length && address >= start && address - start <= length - bytes);
  CHECK(address % PS5_KERNEL_PAGE_SIZE == 0 && bytes % PS5_KERNEL_PAGE_SIZE == 0);
}
}  // namespace

extern "C" {
int ps5_vrange_reserve(size_t bytes, void*, size_t alignment, void** out) {
  CHECK(!base && alignment == unit && bytes >= 0x120000000ull);
  const size_t size = bytes + 2 * unit;
  void* raw = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  CHECK(raw != MAP_FAILED);
  const auto start = reinterpret_cast<uintptr_t>(raw);
  auto aligned = (start + unit - 1) & ~(unit - 1);
  if (std::has_single_bit(aligned)) aligned += unit;
  base = reinterpret_cast<unsigned char*>(aligned);
  length = bytes;
  if (aligned != start) CHECK(munmap(raw, aligned - start) == 0);
  CHECK(munmap(base + bytes, size - (aligned - start) - bytes) == 0);
  *out = base;
  return 0;
}
int ps5_vrange_reserve_at(void*, size_t) { return PS5_SHM_NO_PLACE; }
int ps5_vrange_release(void* where, size_t bytes) {
  CHECK(where == base && bytes == length && !objects && !aliases);
  CHECK(munmap(base, length) == 0);
  base = nullptr;
  return 0;
}
int32_t sceKernelMprotect(const void* address, size_t bytes, int prot) {
  check_range(address, bytes);
  CHECK(!(prot & ~3));
  return mprotect(const_cast<void*>(address), bytes, prot);
}
int32_t sceKernelQueryMemoryProtection(void*, void**, void**, uint32_t*) { return -1; }
int ps5_vrange_commit(void* address, size_t bytes, int prot) {
  return sceKernelMprotect(address, bytes, prot);
}
int ps5_vrange_decommit(void* address, size_t bytes) {
  return sceKernelMprotect(address, bytes, PROT_NONE);
}
int ps5_shm_create(size_t bytes, ps5_shm* block) {
  CHECK(bytes && bytes % unit == 0);
  const int fd = memfd_create("ghwor-memory-test", MFD_CLOEXEC);
  CHECK(fd >= 0 && ftruncate(fd, bytes) == 0);
  *block = {fd, bytes};
  ++objects;
  return 0;
}
int ps5_shm_map(const ps5_shm* block, size_t offset, size_t bytes, void* where,
                int prot, unsigned flags, void** view) {
  check_range(where, bytes);
  CHECK(flags == PS5_SHM_FIXED && offset + bytes <= block->bytes && prot == 3);
  if (fail_at && aliases + 1 == fail_at) return PS5_SHM_NO_PLACE;
  *view = mmap(where, bytes, prot, MAP_SHARED | MAP_FIXED, block->direct_start, offset);
  CHECK(*view == where);
  ++aliases;
  return 0;
}
int ps5_shm_unmap(void* where, size_t bytes, unsigned flags) {
  check_range(where, bytes);
  CHECK(aliases > 0 && flags == PS5_SHM_KEEP_RESERVED);
  CHECK(mmap(where, bytes, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0) == where);
  --aliases;
  return 0;
}
void ps5_shm_destroy(ps5_shm* block) {
  CHECK(objects > 0 && close(block->direct_start) == 0);
  --objects;
}
}  // extern "C"

int main() {
  // Fail a partial first block, then a later block with earlier aliases live.
  for (int fail : {0, 3, 7, 0}) {
    fail_at = fail;
    rex::kernel::GuestAddressSpace space;
    bool ok = space.Initialize();
    if (!ok && !fail) {
      std::fprintf(stderr, "Guest memory initialization failed inside the simulated PS5 reservation\n");
      return 1;
    }
    CHECK(ok == !fail);
    if (!ok) continue;
    CHECK(space.GetVirtualMembase() == base);
    CHECK(space.GetPhysicalMembase() == base + 0x100000000ull);
    for (auto guest : {0x00010000u, 0x40000000u}) {
      auto* heap = space.LookupHeap(guest);
      using namespace rex::kernel;
      CHECK(heap && heap->AllocFixed(guest, unit, unit,
            kMemoryAllocationReserve | kMemoryAllocationCommit,
            kMemoryProtectRead | kMemoryProtectWrite));
      *space.TranslateVirtual(guest) = 0x2d;
      CHECK(base[guest] == 0x2d);
    }
    // The first physical pages have five aliases. The last virtual alias
    // includes a 4 KiB guest offset on the PS5's 16 KiB pages.
    *space.TranslatePhysical(0x11000) = 0x5a;
    for (auto guest : {0x7f011000u, 0xa0011000u, 0xc0011000u, 0xe0010000u})
      CHECK(*space.TranslateVirtual(guest) == 0x5a);
    *space.TranslateVirtual(0x80000008) = 0x31;
    CHECK(*space.TranslateVirtual(0x90000008) == 0x31);
    CHECK(space.HostToGuestVirtual(base + 0x80000008ull) == 0x80000008u);
  }
  CHECK(!base && !objects && !aliases);
  std::puts("PS5 memory startup, shared views, failed allocation cleanup and restart passed.");
}

// Use the generated first-index and note lookups. Only the chart's script
// properties and the eventual player frame are simulated. No music or chart files.
#include "ghwor_pch.h"
#include "guest_qb.h"
#include <cstdio>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "Song test line %d: %s\n", __LINE__, #x); std::abort(); } } while (0)
using guest_qb::L32;
using guest_qb::S32;
namespace {
alignas(64) uint8_t memory[0x40000]{};
constexpr uint32_t player = 0x1000, head = player + 0x180F0, chart = 0x1B000;
constexpr uint32_t array = 0x1C000, data = 0x1D000, notes = 0x1E000, end = 0x20000;
constexpr uint32_t sp = 0x3F000, lr = 0x821403F4;
unsigned total = 160, frames = 0;
}
// Emulate the three read-only script getters used by the two real functions.
REX_EXTERN(sub_82395C20) {
  CHECK(ctx.r3.u32 == chart && ctx.r4.u32 == 0x8F0A786F);
  S32(base, ctx.r6.u32, total);
  ctx.r3.u64 = 1;
}
REX_EXTERN(sub_823960A8) {
  CHECK(ctx.r3.u32 == chart && ctx.r4.u32 == 0x8F0A786F);
  S32(base, ctx.r5.u32, total);
  ctx.r3.u64 = 1;
}
REX_EXTERN(sub_823962F8) {
  CHECK(ctx.r3.u32 == chart && (ctx.r4.u32 == 0x42D87585 || ctx.r4.u32 == 0x4C4E26D4));
  S32(base, ctx.r5.u32, ctx.r4.u32 == 0x42D87585 ? array : end);
  ctx.r3.u64 = 1;
}
REX_EXTERN(sub_8247F680) { std::abort(); }
REX_EXTERN(sub_821918C0);
#include "lookups.inc"

REX_EXTERN(sub_82180BA0);
REX_EXTERN(__imp__sub_82180BA0) {
  CHECK(ctx.r3.u32 == player && ctx.r1.u32 == sp && ctx.lr == lr && ctx.r4.u32 == 123);
  PPCContext read = ctx;
  read.r3.u64 = chart;
  read.r4.u64 = L32(base, head);
  __imp__sub_821918C0(read, base);
  CHECK(read.r3.u32 && L32(base, read.r3.u32 + 4));
  ++frames;
}

int main() {
  auto* base = memory;
  PPCContext ctx{};
  ctx.r1.u64 = sp;
  ctx.lr = lr;
  S32(base, player + 24, chart);
  S32(base, array + 4, 128);
  S32(base, array + 8, data);
  for (unsigned i = 0; i < 128; ++i) {
    const auto note = notes + 12 * i;
    S32(base, data + i * 4, note);
    S32(base, note + 4, 1);
    S32(base, note + 8, i);
  }
  S32(base, end + 4, 1);
  S32(base, end + 8, 0x7FFFFFFF);
  // Reproduce RC8. At 160 notes written into 128 slots, the first 32
  // indices are stale. The original lookup walks the window then returns 0.
  ctx.r3.u64 = chart;
  ctx.r4.u64 = 0;
  __imp__sub_821918C0(ctx, base);
  CHECK(ctx.r3.u32 == 0 && ctx.r11.u32 == 160 && ctx.r6.u32 == 31 && ctx.r7.u32 == 128);
  ctx.r3.u64 = player;
  ctx.r4.u64 = 123;
  sub_82180BA0(ctx, base);
  CHECK(frames == 1 && L32(base, head) == 32);
  for (unsigned i : {32u, 57u, 128u, 159u, 160u}) {
    S32(base, head, i);
    const auto before = frames;
    sub_82180BA0(ctx, base);
    CHECK(frames == before + 1 && L32(base, head) == i);
  }
  // Do not commit a repaired cursor until its slot is populated.
  S32(base, head, 1);
  S32(base, data + 32 * 4, 0);
  sub_82180BA0(ctx, base);
  CHECK(frames == 6 && L32(base, head) == 1);
  S32(base, data + 32 * 4, notes);
  sub_82180BA0(ctx, base);
  CHECK(frames == 7 && L32(base, head) == 32);
  total = 5;
  S32(base, head, 0);
  sub_82180BA0(ctx, base);
  CHECK(frames == 8 && L32(base, head) == 0);
  std::puts("PS5 song input: original null return reproduced, cursor recovery, valid input, end marker and retry passed.");
}

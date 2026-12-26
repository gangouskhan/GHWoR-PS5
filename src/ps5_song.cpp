// Before the first note of each input update, verify the cursor against the
// live chart. The game streams notes through a circular buffer. Its lookup
// returns null for an expired index, but the load at 0x82180C58 assumes a note.
#include "guest_qb.h"
#include <rex/logging/log_category.h>
#include <rex/ppc/context.h>
#include <rex/ppc/hook.h>

#include <atomic>
#include <cstdint>

REX_EXTERN(__imp__sub_82180BA0);  // original guitar/bass player update
REX_EXTERN(__imp__sub_82190FF0);  // first retained note
REX_EXTERN(__imp__sub_821918C0);  // note lookup, including the end marker

namespace {
constexpr uint32_t kChart = 24;
constexpr uint32_t kHead = 0x180F0;
std::atomic<unsigned> retries{}, recoveries{};
}  // namespace

REX_HOOK_RAW(sub_82180BA0) {
  using guest_qb::L32;
  const uint32_t player = ctx.r3.u32;
  if (!player) return;
  const uint32_t chart = L32(base, player + kChart);
  if (!chart) return;

  // These are the game's own integer lookups. Keep the incoming player,
  // stack pointer and return address intact for the actual frame.
  PPCContext probe = ctx;
  probe.r3.u64 = chart;
  __imp__sub_82190FF0(probe, base);
  const int32_t first = probe.r3.s32;
  const int32_t head = static_cast<int32_t>(L32(base, player + kHead));
  const int32_t index = head < first ? first : head;
  probe.r3.u64 = chart;
  probe.r4.s64 = index;
  __imp__sub_821918C0(probe, base);
  const uint32_t note = probe.r3.u32;
  if (!note || !L32(base, note + 4) ||
      (L32(base, note + 4) != 1 && !L32(base, note + 8))) {
    // No playable entry yet. Retry just this player next frame. The caller
    // continues the song, other players and rendering without a return value.
    if (retries.fetch_add(1, std::memory_order_relaxed) < 4)
      REXLOG_WARN("[PS5 chart] waiting for note {}, oldest {}", head, first);
    return;
  }
  if (head < first) {
    // Set the head before the game copies it into its frame locals. Advancing
    // the cursor never manufactures input or marks any skipped notes as hit.
    guest_qb::S32(base, player + kHead, static_cast<uint32_t>(first));
    if (recoveries.fetch_add(1, std::memory_order_relaxed) < 8)
      REXLOG_WARN("[PS5 chart] expired note {}, resumed at {}", head, first);
  }
  __imp__sub_82180BA0(ctx, base);
}

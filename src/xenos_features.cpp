// Shared GHWoR hooks query NativeXRenderer even on Xenos. No NativeX profile
// is installed on Prospero. Xenos supplies the actual graphics driver.
#include <native_x_renderer/native_x_renderer.h>
#include "gh/render.h"
#include <rex/logging/log_category.h>

namespace native_x_renderer {
bool Renders() { return false; }
double AspectFactor() { return 1.0; }
void SetMainActivity(bool playing) { gh::render::stats.activity(playing); }
void ResetTemporalHistory() {}
void ReplaceTexture(uint64_t, const std::filesystem::path&, float) {}
void PreloadTextureImage(const std::filesystem::path&, float) {}
}  // namespace native_x_renderer

void GHStartSongStats() { gh::render::stats.start(); }
void GHEndSongStats() {
  auto& s = gh::render::stats;
  if (!s.active.exchange(false)) return;
  REXLOG_INFO("[PS5 frames] {} | {} queued, {} queue gaps over 25 ms ({} with a new pipeline), "
              "longest {:.2f} ms, "
              "{} skipped for shaders, {} first-use pipelines ({} over 4 ms, worst {:.2f} ms)",
              gh::render::selected().label, s.presents.load(), s.gaps.load(), s.gaps_with_compile.load(),
              s.longest.load() / 1000.0,
              s.skipped.load(), s.misses.load(), s.slow_compiles.load(), s.slowest_compile.load() / 1000.0);
  if (const auto worst = s.worst_six.load()) {
    REXLOG_INFO("[PS5 pacing] queue 1% low over 600 intervals, worst {:.1f} FPS, last {:.1f} FPS",
                gh::render::FrameWindow::fps(worst), gh::render::FrameWindow::fps(s.last_six.load()));
  }
  REXLOG_INFO("[PS5 pipelines] {} deferred in {} batches, wait {:.2f} ms total, {:.2f} ms longest, "
              "{} creation failures", s.parallel.load(), s.batches.load(), s.total_wait.load() / 1000.0,
              s.longest_wait.load() / 1000.0, s.failed.load());
}

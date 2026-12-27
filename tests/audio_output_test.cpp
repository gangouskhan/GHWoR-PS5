#include "gh/audio_output.h"

#include <array>
#include <cassert>
#include <limits>

int main() {
  using gh::audio::StereoOutput;
  gh::audio::OutputMeter meter;
  StereoOutput port;
  std::array<float, 2 * StereoOutput::frames> samples{};
  std::array<const StereoOutput::Block*, 4> submitted{};
  std::array<StereoOutput::Block, 4> copies{};
  // Simulate a port that still uses the last three buffers. Check every
  // sample against the previous conversion including out-of-range input.
  for (unsigned block = 0; block < 257; ++block) {
    for (unsigned n = 0; n < samples.size(); ++n) {
      samples[n] = (static_cast<int>((n + block) % 601) - 300) / 256.f;
    }
    auto& pcm = port.convert(samples);
    for (unsigned i = 1; i <= 3 && i <= block; ++i) {
      const unsigned slot = (block - i) % 4;
      assert(&pcm != submitted[slot] && *submitted[slot] == copies[slot]);
    }
    for (unsigned n = 0; n < samples.size(); ++n) {
      assert(pcm[n] == static_cast<int16_t>(std::clamp(samples[n], -1.f, 1.f) * 32767.f));
    }
    submitted[block % 4] = &pcm;
    copies[block % 4] = pcm;
  }

  samples.fill(0.f);
  meter.observe(samples);
  auto report = meter.take();
  assert(report.blocks == 1 && report.sharp_edges == 0 && report.peak == 0);
  // A discontinuity on the right channel across two reporting windows.
  for (unsigned n = 1; n < samples.size(); n += 2) samples[n] = .25f;
  meter.observe(samples);
  meter.observe(samples);
  report = meter.take();
  assert(report.blocks == 2 && report.sharp_edges == 1 && report.max_edge == .25f);
  assert(!report.invalid && !report.full_scale && report.max_inside == 0);
  meter.discontinuity();
  samples.fill(0.f);
  samples[20] = -1.f;
  samples[21] = 1.f;
  samples[22] = std::numeric_limits<float>::quiet_NaN();
  samples[23] = std::numeric_limits<float>::infinity();
  meter.observe(samples);
  report = meter.take();
  assert(!report.sharp_edges && report.max_inside == 1.f && report.peak == 1.f);
  assert(report.invalid == 2 && report.full_scale == 2);
  auto& pcm = port.convert(samples);
  assert(pcm[20] == -32767 && pcm[21] == 32767 && !pcm[22] && !pcm[23]);
  // An ordinary ramp across the seam isn't an isolated change.
  for (unsigned i = 0; i < samples.size(); ++i) samples[i] = (i / 2) % 2 == 0 ? .2f : 0.f;
  meter.observe(samples);
  meter.observe(samples);
  assert(meter.take().sharp_edges == 0);
}

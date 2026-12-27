#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <utility>

namespace gh::audio {

// Keep the previous three submissions intact. Only the current grain is
// produced, with no extra queued audio and no change to the callback rate.
class StereoOutput {
 public:
  static constexpr unsigned frames = 256;
  using Block = std::array<int16_t, frames * 2>;
  using Input = std::span<const float, frames * 2>;

  const Block& convert(Input input) {
    auto& block = blocks_[next_];
    next_ = (next_ + 1) % blocks_.size();
    for (unsigned i = 0; i < block.size(); ++i) {
      const float value = std::isfinite(input[i]) ? std::clamp(input[i], -1.f, 1.f) : 0.f;
      block[i] = static_cast<int16_t>(value * 32767.f);
    }
    return block;
  }

 private:
  alignas(64) std::array<Block, 4> blocks_{};
  unsigned next_ = 0;
};

// The existing cut detector works on block loudness. Look at stereo samples
// just before PCM conversion as well. A large step with quiet neighbours is
// a candidate for listening tests, not conclusive evidence of an audible click.
class OutputMeter {
 public:
  struct Counts {
    uint32_t blocks = 0, full_scale = 0, invalid = 0, sharp_edges = 0;
    float peak = 0, max_edge = 0, max_inside = 0;
  };

  void observe(StereoOutput::Input in) {
    ++counts_.blocks;
    for (unsigned c = 0; c < 2; ++c) {
      float prev = 0, head = 0, tail = 0;
      for (unsigned i = c; i < in.size(); i += 2) {
        float value = in[i];
        if (!std::isfinite(value)) {
          ++counts_.invalid;
          value = 0.f;
        }
        const float level = std::abs(value);
        if (level >= 1.f) ++counts_.full_scale;
        counts_.peak = std::max(counts_.peak, level);
        if (i >= 2) {
          const float step = std::abs(value - prev);
          counts_.max_inside = std::max(counts_.max_inside, step);
          if (i < 18) head = std::max(head, step);
          if (i >= in.size() - 16) tail = std::max(tail, step);
        }
        prev = value;
      }
      if (ready_ && std::isfinite(in[c])) {
        const float edge = std::abs(in[c] - last_[c]);
        counts_.max_edge = std::max(counts_.max_edge, edge);
        if (edge > 0.08f && edge > 6.f * std::max(head, last_tail_[c])) ++counts_.sharp_edges;
      }
      last_[c] = prev;
      last_tail_[c] = tail;
    }
    ready_ = true;
  }

  // Preserve the two samples and slope history across reporting windows.
  Counts take() { return std::exchange(counts_, Counts{}); }
  void discontinuity() { ready_ = false; }

 private:
  bool ready_ = false;
  std::array<float, 2> last_{}, last_tail_{};
  Counts counts_;
};

}  // namespace gh::audio

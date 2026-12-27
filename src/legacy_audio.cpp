#include "gh/legacy_audio.h"
#include "audio_file.h"

extern "C" {
#include <libvgmstream.h>
}
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace gh::legacy {
namespace {
using Decoder = std::unique_ptr<libvgmstream_t, decltype(&libvgmstream_free)>;

// GH II uses one Vorbis file per song. The game reads its instrument bank
// in bytes, often ending partway through a 12-byte frame. The next request
// needs that frame again. Seeking Vorbis on each overlap rereads whole
// pages and can hold up the backing bank on the game's stream thread.
class BufferedMix final : public launcher::AudioFile {
 public:
  explicit BufferedMix(std::unique_ptr<launcher::AudioFile> source)
      : source_(std::move(source)), block_(kFrames * source_->channels()) {
    channels_ = source_->channels();
    rate_ = source_->rate();
  }

  uint64_t Frames() override { return source_->Frames(); }

  bool Seek(uint64_t frame) override {
    if (frame < start_ || frame > end_) {
      if (!source_->Seek(frame)) return false;
      start_ = end_ = frame;
    }
    position_ = frame;
    return true;
  }

  size_t Read(float* out, size_t frames) override {
    size_t done = 0;
    while (done < frames) {
      if (position_ == end_) {
        const size_t got = source_->Read(block_.data(), kFrames);
        if (!got) break;
        start_ = end_;
        end_ += got;
      }
      const size_t n = std::min<size_t>(end_ - position_, frames - done);
      std::copy_n(block_.data() + (position_ - start_) * channels_, n * channels_,
                  out + done * channels_);
      done += n;
      position_ += n;
    }
    return done;
  }

 private:
  static constexpr size_t kFrames = 8192;
  std::unique_ptr<launcher::AudioFile> source_;
  std::vector<float> block_;
  uint64_t start_ = 0, end_ = 0, position_ = 0;
};

// The game's 12-byte multi-channel frames can straddle reads. Retain the
// last block so overlapping requests never restart an XMA stream.
class DiscAudio final : public launcher::AudioFile {
 public:
  DiscAudio(Decoder decoder, float gain) : stream_(std::move(decoder)), gain_(gain) {
    rate_ = stream_->format->sample_rate;
    channels_ = stream_->format->channels;
  }
  uint64_t Frames() override { return stream_->format->play_samples; }
  bool Seek(uint64_t pos) override {
    if (pos > Frames()) return false;
    if (pos < start_ || pos > end_) {
      // A seek alone leaves the decoder's end-of-stream flag set. The
      // game can reuse a bank after its final block, e.g. on restart.
      if (stream_->decoder->done) libvgmstream_reset(stream_.get());
      libvgmstream_seek(stream_.get(), static_cast<int64_t>(pos));
      start_ = end_ = pos;
    }
    position_ = pos;
    return true;
  }
  size_t Read(float* out, size_t frames) override {
    size_t done = 0;
    while (frames && position_ < Frames()) {
      if (position_ == end_) {
        if (libvgmstream_fill(stream_.get(), block_.data(), kBlock) < 0) break;
        const auto got = stream_->decoder->buf_samples;
        if (got <= 0 || got > kBlock) break;
        start_ = end_;
        end_ += got;
      }
      const size_t count = std::min<uint64_t>(end_ - position_, frames);
      const float* data = &block_[(position_ - start_) * channels_];
      for (size_t i = 0; i < count * channels_; ++i) *out++ = data[i] * gain_;
      done += count;
      position_ += count;
      frames -= count;
    }
    return done;
  }

 private:
  static constexpr int kBlock = 8192;
  Decoder stream_;
  float gain_;
  uint64_t start_ = 0, end_ = 0, position_ = 0;
  std::array<float, kBlock * 2> block_;
};
}  // namespace

std::unique_ptr<launcher::AudioFile> buffer_mix(std::unique_ptr<launcher::AudioFile> source) {
  if (!source || source->channels() <= 0) return {};
  return std::make_unique<BufferedMix>(std::move(source));
}

std::unique_ptr<launcher::AudioFile> open_bank(const std::filesystem::path& file, int subsong, float db) {
  if (subsong < 1 || subsong > 64 || !std::isfinite(db)) return {};
  std::unique_ptr<libstreamfile_t, decltype(&libstreamfile_close)> input(
      libstreamfile_open_from_stdio(file.c_str()), libstreamfile_close);
  if (!input) return {};
  libvgmstream_config_t cfg{};
  cfg.ignore_loop = true;
  cfg.ignore_fade = true;
  cfg.force_sfmt = LIBVGMSTREAM_SFMT_FLOAT;
  Decoder decoder(libvgmstream_create(input.get(), subsong, &cfg), libvgmstream_free);
  if (!decoder) return {};
  const auto& fmt = *decoder->format;
  if (fmt.channels < 1 || fmt.channels > 2 || fmt.sample_format != LIBVGMSTREAM_SFMT_FLOAT ||
      fmt.sample_rate < 22050 || fmt.sample_rate > 48000 || fmt.play_samples < fmt.sample_rate ||
      fmt.play_samples > 30 * 60 * fmt.sample_rate || fmt.subsong_index != subsong) return {};
  return std::make_unique<DiscAudio>(std::move(decoder), std::pow(10.f, std::clamp(db, -60.f, 12.f) / 20.f));
}
}  // namespace gh::legacy

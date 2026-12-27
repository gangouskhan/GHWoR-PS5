#include "gh/legacy_audio.h"
#include "audio_file.h"
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <mutex>
#include <thread>
#include <utility>

namespace gh::legacy {
namespace {
using Clock = std::chrono::steady_clock;
double elapsed_ms(Clock::time_point start) {
  return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

// The two banks request different byte counts and often overlap by one
// sample. Index the original, interleaved floats by absolute source frame.
// At 44.1 kHz we decode about 3 s ahead and retain about 9 s behind. The
// bounded history also covers a short rewind without seeking the file.
constexpr size_t block = 8192;
constexpr size_t slots = 64;
constexpr size_t ahead = 16;
constexpr uint64_t capacity = slots * block;
static_assert(ahead > 0 && ahead < slots);

class SongBuffer {
 public:
  SongBuffer(std::unique_ptr<launcher::AudioFile> source, uint64_t length, MixReport report)
      : channels(source->channels()), rate(source->rate()), frames(length),
        source_(std::move(source)), report_(std::move(report)),
        ring_(new float[capacity * channels]), scratch_(new float[block * channels]),
        target_(std::min<uint64_t>(frames, ahead * block)) {
    stats_.rate = rate;
    worker_ = std::thread([this] { produce(); });
  }

  ~SongBuffer() {
    {
      std::lock_guard lock(state_);
      stop_ = true;
    }
    work_.notify_one();
    worker_.join();
    if (report_) report_(stats_);
  }

  const int channels;
  const uint32_t rate;
  const uint64_t frames;

  size_t read(uint64_t pos, float* out, size_t count) {
    // Only one reader may move the window while waiting for missing data.
    // The worker never acquires this lock, and decodes outside state_.
    std::lock_guard request(request_);
    size_t done = 0;
    while (done < count && pos < frames) {
      std::unique_lock lock(state_);
      if (pos < first_ || pos > end_) {
        first_ = end_ = pos - pos % block;
        target_ = end_;
        failed_ = false;
      }
      const uint64_t target = std::min(frames, pos - pos % block + ahead * block);
      if (target > target_ || failed_) {
        failed_ = false;
        target_ = std::max(target_, target);
        work_.notify_one();
      }
      if (pos >= end_) {
        // The first fill after opening or repositioning is expected. Log
        // genuine read-ahead misses separately from those initial waits.
        const bool priming = first_ == end_;
        const auto start = Clock::now();
        ready_.wait(lock, [&] { return pos < end_ || failed_; });
        const double ms = elapsed_ms(start);
        if (priming) {
          stats_.max_prime_ms = std::max(stats_.max_prime_ms, ms);
        } else {
          ++stats_.waits;
          if (ms > stats_.max_wait_ms) {
            stats_.max_wait_ms = ms;
            stats_.worst_wait_frame = pos;
          }
        }
        if (pos >= end_) break;
      }
      const size_t n = std::min<uint64_t>({count - done, end_ - pos, capacity - pos % capacity});
      std::copy_n(ring_.get() + (pos % capacity) * channels, n * channels, out + done * channels);
      pos += n;
      done += n;
      stats_.served += n;
    }
    return done;
  }

 private:
  // One thread owns the decoder. A failed or short source read must never
  // publish uninitialised data. Retry a stalled read once at its exact frame.
  bool decode(uint64_t at, size_t count) {
    size_t done = 0;
    bool retried = false;
    while (done < count) {
      if (decoder_pos_ != at + done) {
        ++stats_.seeks;
        if (!source_->Seek(at + done)) return false;
        decoder_pos_ = at + done;
      }
      const size_t got = source_->Read(scratch_.get() + done * channels, count - done);
      if (got < count - done) ++stats_.short_reads;
      if (!got) {
        decoder_pos_ = UINT64_MAX;
        if (retried) return false;
        retried = true;
        continue;
      }
      done += got;
      decoder_pos_ += got;
      stats_.decoded += got;
    }
    return true;
  }

  void produce() {
    std::unique_lock lock(state_);
    for (;;) {
      work_.wait(lock, [&] { return stop_ || (!failed_ && end_ < target_); });
      if (stop_) return;
      const uint64_t at = end_;
      const size_t count = std::min<uint64_t>(block, frames - at);
      lock.unlock();
      const auto start = Clock::now();
      bool ok = false;
      try {
        ok = decode(at, count);
      } catch (...) {
        decoder_pos_ = UINT64_MAX;
      }
      stats_.max_decode_ms = std::max(stats_.max_decode_ms, elapsed_ms(start));
      ++stats_.refills;
      lock.lock();
      if (stop_) return;
      // A seek during I/O invalidates this block unless the new window
      // actually needs the same absolute frame.
      if (at != end_) continue;
      if (ok) {
        std::copy_n(scratch_.get(), count * channels, ring_.get() + (at % capacity) * channels);
        end_ += count;
        if (end_ - first_ > capacity) first_ += block;
      } else {
        ++stats_.failures;
        failed_ = true;
      }
      ready_.notify_one();
    }
  }

  std::unique_ptr<launcher::AudioFile> source_;
  MixReport report_;
  std::unique_ptr<float[]> ring_, scratch_;
  uint64_t decoder_pos_ = 0;  // worker only
  std::mutex request_, state_;
  std::condition_variable work_, ready_;
  uint64_t first_ = 0, end_ = 0, target_;
  bool stop_ = false, failed_ = false;
  MixStats stats_;
  std::thread worker_;
};

class MixReader final : public launcher::AudioFile {
 public:
  explicit MixReader(std::shared_ptr<SongBuffer> song) : song_(std::move(song)) {
    channels_ = song_->channels;
    rate_ = song_->rate;
  }
  uint64_t Frames() override { return song_->frames; }
  bool Seek(uint64_t frame) override {
    if (frame > Frames()) return false;
    position_ = frame;
    return true;
  }
  size_t Read(float* out, size_t count) override {
    const auto n = song_->read(position_, out, count);
    position_ += n;
    return n;
  }
 private:
  std::shared_ptr<SongBuffer> song_;
  uint64_t position_ = 0;
};
}  // namespace

MixOpener share_mix(MixOpener open, uint64_t frames, MixReport report) {
  struct Group {
    std::mutex mutex;
    std::weak_ptr<SongBuffer> active;
  };
  return [group = std::make_shared<Group>(), open = std::move(open), frames,
          report = std::move(report)]() -> std::unique_ptr<launcher::AudioFile> {
    std::lock_guard lock(group->mutex);
    auto song = group->active.lock();
    if (!song) {
      auto source = open();
      if (!source || !frames || source->channels() < 1 || source->channels() > 6 ||
          !source->rate() || frames > 1800ull * source->rate())
        return buffer_mix(std::move(source));
      try {
        song = std::make_shared<SongBuffer>(std::move(source), frames, report);
      } catch (const std::exception&) {
        // Thread or buffer unavailable: the previous synchronous path is
        // still usable, with its own file handle for each bank.
        if (report) report(MixStats{.fallback = true});
        return buffer_mix(open());
      }
      group->active = song;
    }
    return std::make_unique<MixReader>(std::move(song));
  };
}
}  // namespace gh::legacy

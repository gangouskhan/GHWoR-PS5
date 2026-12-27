#include "gh/legacy_audio.h"
#include "audio_file.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <future>
#include <latch>
#include <stdexcept>
#include <thread>
#include <vector>

namespace {
using namespace std::chrono_literals;
using gh::legacy::MixStats;
using gh::legacy::share_mix;
using launcher::AudioFile;

constexpr uint64_t length = 1800007;  // several wraps and a partial final block
constexpr size_t block = 8192;

struct State {
  std::atomic<int> opens{}, closes{}, seeks{}, reads{};
  std::latch blocked{1}, release{1};
  bool stall = false, shorten = false, broken = false;
};

class Counter final : public AudioFile {
 public:
  Counter(State& state, int channels) : state_(state) {
    ++state_.opens;
    rate_ = 44100;
    channels_ = channels;
  }
  ~Counter() override { ++state_.closes; }
  uint64_t Frames() override { return length; }
  bool Seek(uint64_t frame) override {
    ++state_.seeks;
    cursor_ = frame;
    return frame <= length;
  }
  size_t Read(float* out, size_t n) override {
    const auto call = ++state_.reads;
    if (state_.broken) throw std::runtime_error("read error");
    if (state_.stall && call == 3) {
      state_.blocked.count_down();
      state_.release.wait();
    }
    if (state_.shorten && call == 1) return 0;
    if (state_.shorten && call == 2) n = 17;
    n = std::min<uint64_t>(n, length - cursor_);
    for (size_t i = 0; i < n * channels_; ++i) out[i] = float(cursor_ * channels_ + i);
    cursor_ += n;
    return n;
  }
 private:
  State& state_;
  uint64_t cursor_ = 0;
};

void check(AudioFile& f, uint64_t frame, size_t n) {
  assert(f.Seek(frame));
  std::vector<float> samples(n * f.channels(), -1.f);
  const size_t got = f.Read(samples.data(), n);
  assert(got == std::min<uint64_t>(length - frame, n));
  for (size_t i = 0; i < got * f.channels(); ++i) assert(samples[i] == float(frame * f.channels() + i));
  for (size_t i = got * f.channels(); i < samples.size(); ++i) assert(samples[i] == -1.f);
}

void pair(int channels) {
  State state;
  MixStats summary;
  auto factory = share_mix([&] { return std::make_unique<Counter>(state, channels); },
                           length, [&](const MixStats& s) { summary = s; });
  auto copy = factory;
  auto a = factory(), b = copy();
  assert(a && b && state.opens == 1);
  assert(a->Frames() == length && b->channels() == channels && b->rate() == 44100);
  // The banks make different, overlapping requests for the same source.
  for (uint64_t p = 0; p < length; p += 6851) {
    check(*a, p, 6852);
    check(*b, p, 6851);
  }
  check(*b, length, 1);
  assert(!a->Seek(length + 1));
  check(*a, length - 100000, 5500);
  a.reset();
  assert(state.closes == 0);
  check(*b, length - 1, 10);
  b.reset();
  assert(summary.seeks == 0 && state.closes == 1);
  assert(summary.decoded == length && summary.served >= length * 2);
  assert(summary.refills == (length + block - 1) / block && !summary.failures);
  // Reusing the two library descriptors after a close creates a fresh worker.
  a = factory();
  b = copy();
  assert(state.opens == 2);
  check(*a, length - 7, 200);
  check(*b, 0, 15);
  std::thread other([&] {
    for (int i = 0; i < 50; ++i) check(*a, length - 20007 - i * 799, 18741);
  });
  for (int i = 0; i < 50; ++i) check(*b, i * 3801, 12345);
  other.join();
  check(*a, 0, 5);
  a.reset();
  b.reset();
  assert(summary.seeks > 0 && !summary.failures && state.closes == 2);
}

void delayed_source() {
  State state;
  state.stall = true;
  auto open = share_mix([&] { return std::make_unique<Counter>(state, 6); }, length);
  auto a = open(), b = open();
  // Stall the third read. No consumer has asked for even the first yet.
  state.blocked.wait();
  auto cached = std::async(std::launch::async, [&] {
    check(*a, block - 5, 14);
    check(*b, 0, 50);
  });
  assert(cached.wait_for(3s) == std::future_status::ready);
  cached.get();
  auto jump = std::async(std::launch::async, [&] { check(*b, length - 313, 300); });
  assert(jump.wait_for(10ms) == std::future_status::timeout);
  state.release.count_down();
  jump.get();
  check(*a, 1, 20000);
}

void errors() {
  State state;
  state.shorten = true;
  MixStats stats;
  auto open = share_mix([&] { return std::make_unique<Counter>(state, 6); }, length,
                        [&](const MixStats& s) { stats = s; });
  check(*open(), 0, block * 2);
  assert(stats.short_reads == 2 && stats.seeks == 1 && !stats.failures);
  state.broken = true;
  float out[6]{};
  assert(open()->Read(out, 1) == 0 && out[0] == 0);
  assert(stats.failures && !stats.served);
  assert(!share_mix([] { return std::unique_ptr<AudioFile>{}; }, length)());
}
}  // namespace

int main() {
  for (int n : {4, 5, 6}) pair(n);
  delayed_source();
  errors();
}

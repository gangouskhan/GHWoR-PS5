// A synthetic FSB3 bank containing silence and sample impulses only.
#include "gh/legacy_audio.h"
#include "audio_file.h"
#include "fixture/fsb.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <vector>

namespace fs = std::filesystem;
using gh::legacy::open_bank;

#ifdef GH_TEST_NO_DUP
// Native PS5 apps terminate on this call, before a fallback can run.
extern "C" int __wrap_dup(int) { std::abort(); }
#endif

namespace {
// A frame counter on all six channels makes any discontinuity visible.
class CounterStream final : public launcher::AudioFile {
 public:
  CounterStream() { channels_ = 6; rate_ = 44100; }
  uint64_t Frames() override { return 2 * rate_ + 7; }
  bool Seek(uint64_t at) override {
    ++seeks;
    if (at > Frames()) return false;
    cursor_ = at;
    return true;
  }
  size_t Read(float* out, size_t n) override {
    ++reads;
    n = std::min<size_t>(n, Frames() - cursor_);
    for (size_t i = 0; i < n * 6; ++i) out[i] = float(cursor_ * 6 + i);
    cursor_ += n;
    return n;
  }
  unsigned seeks = 0, reads = 0;

 private:
  uint64_t cursor_ = 0;
};

void split_frames() {
  assert(!gh::legacy::buffer_mix(nullptr));
  for (size_t chunk : {2048, 4096, 16384, 65536, 65537}) {
    auto raw = std::make_unique<CounterStream>();
    auto* source = raw.get();
    auto mix = gh::legacy::buffer_mix(std::move(raw));
    assert(mix && mix->rate() == 44100 && mix->channels() == 6);
    const uint64_t frames = mix->Frames(), bytes = frames * 12;
    std::vector<float> samples(6 * (chunk / 12 + 2));
    auto check = [&](uint64_t first, size_t count) {
      assert(mix->Seek(first));
      const size_t got = mix->Read(samples.data(), count);
      assert(got == std::min<size_t>(count, frames - first));
      for (size_t i = 0; i < 6 * got; ++i) assert(samples[i] == float(first * 6 + i));
    };
    // The first read includes the bank header. Adjacent byte ranges can
    // require the same PCM frame twice, including at the end of a block.
    for (uint64_t pos = 0; pos < bytes;) {
      const auto end = std::min<uint64_t>(bytes, pos + (pos ? chunk : chunk - 128));
      check(pos / 12, (end + 11) / 12 - pos / 12);
      pos = end;
    }
    assert(source->seeks == 0 && source->reads <= 12);
    check(frames, 2);
    check(frames - 1, 5);
    assert(source->seeks == 0);
    check(0, 2);
    check(8191, 5);
    check(50000, 20);
    assert(source->seeks == 2);
    assert(!mix->Seek(frames + 1));
    check(0, 4);
  }
}
}  // namespace

int main() {
  split_frames();
  auto temp = (fs::temp_directory_path() / "gh-bank-XXXXXX").string();
  assert(mkdtemp(temp.data()));
  const auto file = fs::path(temp) / "test.fsb.xen";
  constexpr unsigned frames = 24000;
  auto bank = pcm_bank(2, frames);
  std::ofstream(file, std::ios::binary).write(reinterpret_cast<const char*>(bank.data()), bank.size());
  assert(!open_bank(file, 0, 0) && !open_bank(file, 3, 0));
  assert(!open_bank(file, 1, std::numeric_limits<float>::quiet_NaN()));
  auto a = open_bank(file, 2, 0);
  auto b = open_bank(file, 1, -6.0206f);
  assert(a && b && a->channels() == 2 && a->rate() == frames && a->Frames() == frames);
  std::array<float, 8> out{};
  auto impulse = [&] {
    assert(std::abs(out[0] - 0.5f) < 2e-5 && std::abs(out[1] + 0.25f) < 2e-5);
  };
  assert(a->Read(out.data(), 2) == 2 && out[2] == 0 && out[3] == 0);
  impulse();
  assert(a->Seek(8191) && a->Read(out.data(), 3) == 3);
  impulse();
  assert(out[2] == out[0] && out[3] == out[1] && out[4] == 0 && out[5] == 0);
  for (auto i : {8192u, 16386u, 0u, 8191u, frames - 1}) {
    assert(a->Seek(i) && a->Read(out.data(), 1) == 1);
    impulse();
  }
  assert(!a->Seek(frames + 1) && a->Read(out.data(), 4) == 0);
  assert(a->Seek(frames - 1) && a->Read(out.data(), 4) == 1);
  impulse();
  assert(b->Read(out.data(), 1) == 1);
  assert(std::abs(out[0] - 0.125f) < 1e-5 && std::abs(out[1] + 0.125f) < 1e-5);
  a.reset();
  b.reset();
  fs::remove_all(temp);
}

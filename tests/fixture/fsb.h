#pragma once
#include <cassert>
#include <cstddef>
#include <vector>

// Minimal FSB3 bank with stereo PCM, silence and sparse test impulses.
inline std::vector<unsigned char> pcm_bank(unsigned sounds, unsigned frames) {
  assert(sounds && sounds <= 8 && frames >= 24000 && frames <= 240000);
  const unsigned header = 24 + sounds * 64;
  std::vector<unsigned char> bank(header + frames * 4 * sounds);
  auto put = [&](size_t offset, unsigned x, int width = 4) {
    for (int i = 0; i < width; ++i) bank.at(offset + i) = x >> (8 * i);
  };
  put(0, 0x33425346);
  put(4, sounds);
  put(8, sounds * 64);
  put(12, frames * 4 * sounds);
  put(16, 0x30000);
  for (unsigned n = 0; n < sounds; ++n) {
    const auto base = 24 + 64 * n;
    put(base, 64, 2);
    put(base + 2, 'a' + n);
    put(base + 32, frames);
    put(base + 36, 4 * frames);
    put(base + 48, 0x151); // signed stereo PCM16, no looping
    put(base + 52, 24000);
    put(base + 62, 2, 2);
    for (unsigned i : {0u, 8191u, 8192u, 16386u, frames - 1}) {
      auto offset = header + 4 * (frames * n + i);
      put(offset, n ? 16384 : 8192, 2);
      put(offset + 2, 65536 - 8192, 2);
    }
  }
  return bank;
}

#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>

namespace launcher { class AudioFile; }
namespace gh::legacy {
// vgmstream numbers the sounds inside a bank from one.
std::unique_ptr<launcher::AudioFile> open_bank(const std::filesystem::path& file, int subsong, float db);

// Keep split sample frames in memory when a bank mixes a multichannel file.
std::unique_ptr<launcher::AudioFile> buffer_mix(std::unique_ptr<launcher::AudioFile> source);

// Only the instrument and backing readers for one installed GH II song share
// a decoder. The library keeps the factory, never an open song or a thread.
using MixOpener = std::function<std::unique_ptr<launcher::AudioFile>()>;
struct MixStats {
  uint64_t decoded = 0, served = 0, refills = 0, seeks = 0;
  uint64_t short_reads = 0, failures = 0, waits = 0, worst_wait_frame = 0;
  double max_decode_ms = 0, max_wait_ms = 0, max_prime_ms = 0;
  uint32_t rate = 0;
  bool fallback = false;
};
using MixReport = std::function<void(const MixStats&)>;
MixOpener share_mix(MixOpener open, uint64_t frames, MixReport report = {});
}

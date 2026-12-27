// The early disc games predate WoR's DLC layout. Feed their playable charts
// and original streams to Ultimate Edition's game-file provider instead.
#include "gh/legacy.h"
#include "gh/gh2_midi.h"
#include "gh/gh3_disc.h"
#include "gh/legacy_audio.h"
#include "audio_file.h"
#include "gh_formats.h"
#include "song_import.h"
#include "HdrFile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <set>
#include <span>
#include <stdexcept>
#include <unordered_map>

namespace gh::legacy {
namespace {
using namespace install;
using Bytes = std::vector<uint8_t>;
using launcher::SourceFiles;
namespace fs = std::filesystem;

void check(bool ok, const std::string& why) {
  if (!ok) throw std::runtime_error(why);
}

void write(const Path& file, std::span<const uint8_t> data) {
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()), data.size());
  out.close();
  check(out.good(), "Cannot finish writing " + file.filename().string() + ". Check free space.");
}

uint32_t le32(const Bytes& bytes, size_t p) {
  return bytes.at(p) | uint32_t(bytes.at(p + 1)) << 8 | uint32_t(bytes.at(p + 2)) << 16 |
         uint32_t(bytes.at(p + 3)) << 24;
}

struct Gh2Info {
  const char *key, *title, *artist;
  bool coop;
  int preview_ms, channels;
  float backing_db, guitar_db, bass_db;
};
constexpr Gh2Info gh2[] = {
#include "gh2_catalog.inc"
};

class Gh2Disc {
 public:
  Gh2Disc(const SourceFiles& files, const Path& stage) : files_(files) {
    // Only the matching retail song catalog has a verified stem layout.
    // Use the stock Onyx archive reader. Keep the 2 GiB ARK on the disc.
    auto index = files.Read("gen/main.hdr");
    check(index && index->size() == 411094 && iso::Crc32(index->data(), index->size()) == 0xefc339bb,
          "Unrecognized GH II disc catalog. Expected the Xbox 360 retail version.");
    const Path header = stage / "main.hdr";
    write(header, *index);
    FileCollection entries;
    std::vector<s64> sizes;
    int version = 0;
    bool flag = false;
    const bool ok = HdrFile().Read(header.c_str(), entries, sizes, flag, version);
    fs::remove(header);
    check(ok && version == 3 && sizes.size() == 1 && sizes.front() > 0, "Unreadable GH II catalog");
    const FileCollection& catalog = entries;
    FileEntrySetCIter it;
    for (auto* file = catalog.First(it); file; file = catalog.Next(it)) {
      if (!file->Arkname() || file->IsExternal()) continue;
      auto key = lower(file->Arkname());
      if (!key.starts_with("songs/") || !(key.ends_with(".mogg") || key.ends_with(".mid"))) continue;
      check(file->Offset() >= 0 && file->Arksize() > 0 && file->Arksize() <= (96 << 20) &&
            file->Offset() <= sizes.front() - file->Arksize(), "Bad GH II media size");
      files_by_path_.emplace(key, Span{uint64_t(file->Offset()), size_t(file->Arksize())});
    }
  }

  Bytes read(const std::string& name) const {
    auto i = files_by_path_.find(name);
    check(i != files_by_path_.end(), "Missing GH II track " + name);
    auto data = files_.ReadRange("gen/main_0.ark", i->second.offset, i->second.size);
    check(data && data->size() == i->second.size, "Cannot read GH II track " + name);
    return std::move(*data);
  }

 private:
  struct Span { uint64_t offset; size_t size; };
  const SourceFiles& files_;
  std::unordered_map<std::string, Span> files_by_path_;
};

std::string id_for(const Tracklist& game, const std::string& key) {
  char hex[9];
  std::snprintf(hex, sizeof(hex), "%08x", gh::Key(key));
  return game.source + "_" + hex;
}

struct Duration {
  uint32_t rate;
  uint64_t frames;
};

Duration measure(launcher::AudioFile* file, int expected_channels) {
  check(file && file->channels() == expected_channels && file->rate() >= 22050 && file->rate() <= 48000,
        "Cannot open the disc audio");
  const auto frames = file->Frames();
  check(frames >= file->rate() && frames <= 1800ull * file->rate(), "Invalid song length");
  std::vector<float> samples(expected_channels * 1024);
  check(file->Read(samples.data(), 1024) == 1024 &&
        std::all_of(samples.begin(), samples.end(), [](float v) { return std::isfinite(v); }),
        "Cannot play the disc audio");
  return {file->rate(), frames};
}

Duration gh2_audio(const Gh2Info& info, const Bytes& data, const Path& stage,
                   const std::string& id, std::ostream& manifest) {
  const auto first = le32(data, 4);
  check(le32(data, 0) == 10 && first >= 8 && first + 64ull <= data.size() &&
        le32(data, first) == 0x5367674f, "Missing GH II Vorbis audio");
  auto size = data.size() - first;
  const std::string filename = id + ".ogg";
  write(stage / filename, std::span(data).subspan(first));
  auto decoder = launcher::AudioFile::Open({stage / filename, {}, {}});
  auto length = measure(decoder.get(), info.channels);
  manifest << "package=" << filename << "\npackage_size=" << size << "\nextents=0+" << size
           << "\npreview_start=" << info.preview_ms << '\n';
  std::array<std::string, 4> mix;
  const int lead_channels = info.channels == 4 ? 1 : 2;
  auto add = [&](int part, int first_channel, int n, float db) {
    const float level = std::pow(10.f, db / 20.f) * (n == 1 ? 0.70710678f : 1.f);
    for (int target : {part, 3}) {
      // A GH II preview sums all three stems. Match the level of the
      // pre-mixed GH III previews (-9 dB), leaving in-song levels intact.
      const float gain = target == 3 ? level * 0.35481339f : level;
      for (int j = 0; j < n; ++j) {
        const auto row = std::to_string(first_channel + j) + ":" +
            std::to_string(j == 0 ? gain : 0.f) + ":" + std::to_string(j == n - 1 ? gain : 0.f);
        mix[target] += (mix[target].empty() ? "" : ",") + row;
      }
    }
  };
  add(0, 0, 2, info.backing_db);
  add(1, 2, lead_channels, info.guitar_db);
  add(2, 2 + lead_channels, info.channels - 2 - lead_channels, info.bass_db);
  constexpr const char* names[] = {"song", "guitar", "bass", "preview"};
  for (size_t i = 0; i < mix.size(); ++i) manifest << "mix=" << names[i] << '|' << mix[i] << '\n';
  return length;
}

Duration gh3_audio(const SourceFiles& files, const Gh3Song& info, const Path& stage,
                   const std::string& id, std::ostream& manifest) {
  const auto path = stage / (id + ".fsb.xen");
  check(info.bank_bytes <= (128u << 20), "Unexpected disc bank size");
  {
    auto bank = files.Read(info.bank);
    check(bank && bank->size() == info.bank_bytes, "Incomplete music bank for " + info.key);
    write(path, *bank);
  }
  Duration total{};
  auto part = [&](const char* name, int index, float volume, bool preview = false) {
    auto decoder = open_bank(path, index + 1, volume);
    auto length = measure(decoder.get(), 2);
    check(!total.rate || length.rate == total.rate, "Inconsistent music bank sample rates");
    if (preview) manifest << "preview_frames=" << length.frames << '\n';
    else {
      total.rate = length.rate;
      total.frames = std::max(total.frames, length.frames);
    }
    manifest << "fsb_stem=" << name << '|' << index + 1 << '|' << volume << '\n';
  };
  part("guitar", info.guitar, info.guitar_db);
  part("bass", info.rhythm, info.guitar_db);
  part("song", info.backing, info.backing_db);
  if (info.preview >= 0) part("preview", info.preview, 0, true);
  return total;
}

// Retain each game's authored difficulty tracks. The Quickplay+ rating bars
// are a density estimate for the older games, which predate the ten-bar scale.
int rating(const launcher::CustomSong& chart, const std::string& part, int seconds) {
  const auto it = chart.sections.find(part + "expertinstrument");
  if (it == chart.sections.end() || it->second.data.empty()) return 0;
  return std::clamp(int(it->second.data.size() / 8.0 / seconds * 1.55 + .5), 1, 10);
}

void save_song(std::ostream& manifest, const Path& stage, const launcher::CustomSong& chart,
               const std::string& title, const std::string& artist, Duration duration) {
  const int seconds = int((duration.frames + duration.rate - 1) / duration.rate);
  const int guitar = rating(chart, "guitar", seconds), bass = rating(chart, "bass", seconds);
  check(guitar > 0 && chart.sections.contains("fretbar") && chart.sections.contains("timesig"),
        "Missing playable chart for " + title);
  check(title.size() <= 192 && artist.size() <= 192 && title.find_first_of("\r\n") == std::string::npos &&
        artist.find_first_of("\r\n") == std::string::npos, "Bad song label");
  const auto file = chart.id + "_song.pak.xen";
  auto pak = launcher::CustomSongPak(chart);
  check(!pak.empty(), "Cannot build chart for " + title);
  write(stage / file, pak);
  manifest << "title=" << title << "\nartist=" << artist << "\nguitar=" << guitar << "\nbass=" << bass
           << "\nband=" << std::max(guitar, bass) << "\nrate=" << duration.rate << "\nframes=" << duration.frames
           << "\nduration=" << seconds << "\ngain_db=0\nfile=data\\songs\\" << file << '|' << file << "\n\n";
  check(bool(manifest), "Cannot write song library");
}
}  // namespace

int import_disc(const SourceFiles& files, const Tracklist& game, const Path& stage, const Notify& notify) {
  std::ofstream library(stage / "library.txt", std::ios::binary);
  std::set<uint32_t> seen;
  int done = 0;
  auto song = [&](const auto& info, int count, auto render) {
    const auto id = id_for(game, info.key);
    check(seen.insert(gh::Key(id)).second, "Duplicate song ID");
    try {
      library << "[song]\nid=" << id << "\nsource=" << game.source << "\n";
      render(id);
    } catch (const std::exception& e) {
      throw std::runtime_error(std::string(info.key) + ": " + e.what());
    }
    ++done;
    notify({Kind::progress, game.name, std::to_string(done) + " of " + std::to_string(count) +
            " songs", done * 100 / count});
  };
  if (game.source == "gh2") {
    Gh2Disc disc(files, stage);
    for (const auto& info : gh2) song(info, std::size(gh2), [&](const std::string& id) {
      const auto stem = std::string("songs/") + info.key + "/" + info.key;
      const auto chart = gh2_chart(disc.read(stem + ".mid"), id, info.coop);
      const auto audio = gh2_audio(info, disc.read(stem + (info.coop ? "_coop.mogg" : ".mogg")),
                                   stage, id, library);
      save_song(library, stage, chart, info.title, info.artist, audio);
    });
  } else {
    const auto songs = gh3_list(files, game.source == "gha");
    // Missing charts can be stale catalog references or a partial ISO.
    // Check the playable set before writing hundreds of MiB of banks.
    check(int(songs.size()) == game.songs,
          "Disc catalog incomplete. Found " + std::to_string(songs.size()) + " of " +
          std::to_string(game.songs) + " playable songs. Check the ISO.");
    for (const auto& info : songs) song(info, int(songs.size()), [&](const std::string& id) {
      const auto chart = gh3_chart(files, info, id);
      const auto audio = gh3_audio(files, info, stage, id, library);
      library << "year=" << info.year << "\nsinger=" << (info.female ? "female" : "male") << '\n';
      save_song(library, stage, chart, info.title, info.artist, audio);
    });
  }
  library.close();
  check(library.good() && done > 0, "Cannot finish the disc song library");
  return done;
}
}  // namespace gh::legacy

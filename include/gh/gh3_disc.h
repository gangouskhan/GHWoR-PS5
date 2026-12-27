#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace launcher {
class SourceFiles;
struct CustomSong;
}  // namespace launcher

namespace gh::legacy {

// The bank is relative to the disc root. Sample numbers from the DAT are
// zero-based. Keep the selected set together, including its matching chart.
struct Gh3Song {
  std::string key, title, artist, year, bank;
  unsigned preview_ms = 0;
  int guitar = -1, rhythm = -1, backing = -1, preview = -1;
  bool coop = false, female = false;
  float guitar_db = 0, backing_db = 0, hopo_scale = 2.95f;
  uint32_t bank_bytes = 0;
  std::map<uint32_t, std::u16string> marker_names;
};

std::vector<Gh3Song> gh3_list(const launcher::SourceFiles& files, bool aerosmith);
launcher::CustomSong gh3_chart(const launcher::SourceFiles& files, const Gh3Song& song,
                               const std::string& id);

}  // namespace gh::legacy

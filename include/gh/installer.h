#pragma once
#include "gh/iso.h"

#include <filesystem>
#include <functional>
#include <string>
#include <string_view>

namespace gh::install {
using Path = std::filesystem::path;
enum class Kind { log, progress, warning, error };
struct Event {
  Kind kind;
  std::string title, detail;
  int percent = -1;
};
using Notify = std::function<void(const Event&)>;
struct Result {
  bool ready = false;
  bool installed = false;
  int imported = 0, songs = 0, warnings = 0, looks = 0;
};

inline constexpr uint32_t kWarriors = 0x41560883;
inline constexpr uint32_t kCrc = 0x62201F03;
inline constexpr uint64_t kXexSize = 10'006'528;
inline constexpr char kIndex[] = "gxnova-dlc-index";
inline Path content(const Path& home) {
  return home / "userdata/0000000000000000/41560883/00000002";
}
inline std::string lower(std::string s) {
  for (char& c : s) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    if (c == '\\') c = '/';
  }
  return s;
}

// Reads ISOs from home/isos without modifying the files. A failed optional import is non-fatal.
Result prepare(const Path& home, const Notify& notify);

struct Tracklist {
  uint32_t id;
  const char* name;
  std::string folder;
  int songs;
  std::string source;
  bool legacy() const { return source == "gh2" || source == "gh3" || source == "gha"; }
  bool characters() const { return !source.empty() && source != "gh2"; }
  Path song_path(const Path& home) const {
    return legacy() ? home / "userdata/legacy" / source : content(home) / folder;
  }
};
Tracklist identify(uint32_t id);
int convert(const Tracklist& game, const Path& path, const iso::Image& image,
            const Path& assets, const Path& staging, const Notify& notify);
int convert_characters(const Tracklist& game, const Path& path, const iso::Image& image,
                       const Path& assets, const Path& staging, const Notify& notify);
enum class Merge { current, unnecessary, staged };
Merge merge(const Path& home, const Path& assets, const Notify& notify);
}  // namespace gh::install

// GXNova owns the conversions and index format. The console adapter exposes
// files by read-only ISO extents and uses ReXGlue's per-title directory.
#include "gh/installer.h"
#include "gh/legacy.h"
#include "gh/song_jobs.h"
#include "dlc.h"
#include "dlc_index.h"
#include "import_versions.h"
#include "song_import.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <stdexcept>
#include <unordered_map>

namespace fs = std::filesystem;
using gh::install::lower;

namespace launcher {
const std::vector<SourceGameInfo>& SourceGames() {
  static const std::vector<SourceGameInfo> games = {
      {SourceGame::kGh3, "gh3", "Guitar Hero III", 0x415607F7},
      {SourceGame::kGha, "gha", "Guitar Hero Aerosmith", 0x41560819},
      {SourceGame::kGhwt, "ghwt", "Guitar Hero World Tour", 0x4156081A},
      {SourceGame::kGhm, "ghm", "Guitar Hero Metallica", 0x41560830},
      {SourceGame::kGhsh, "ghsh", "Guitar Hero Smash Hits", 0x4156083E},
      {SourceGame::kGhvh, "ghvh", "Guitar Hero Van Halen", 0x4156083D},
      {SourceGame::kGh5, "gh5", "Guitar Hero 5", 0x41560840},
      {SourceGame::kBh, "bh", "Band Hero", 0x4156085C}};
  return games;
}

fs::path DlcFolder(const fs::path& home) { return gh::install::content(home); }

std::vector<fs::path> GameContentSources(const fs::path& home) {
  std::vector<fs::path> paths;
  const auto dlc = DlcFolder(home);
  if (!fs::is_directory(dlc)) return paths;
  for (const auto& entry : fs::directory_iterator(dlc)) {
    const auto name = lower(entry.path().filename().string());
    if (entry.is_symlink() || !entry.is_directory() || name.starts_with("gxnova-") ||
        name.starts_with('.')) continue;
    paths.push_back(entry.path());
  }
  std::sort(paths.begin(), paths.end());
  return paths;
}

bool ReadRootFiles(const fs::path& source, const std::function<bool(const std::string&)>& want,
                   size_t max_bytes, std::vector<RootFile>& out, std::string* name) {
  if (!fs::is_directory(source)) return false;
  if (name) *name = source.filename().string();
  for (const auto& entry : fs::directory_iterator(source)) {
    auto filename = lower(entry.path().filename().string());
    if (!want(filename) || entry.is_symlink() || !entry.is_regular_file()) continue;
    const auto n = entry.file_size();
    if (n == 0 || n > max_bytes) throw std::runtime_error("Invalid content index size");
    RootFile file{std::move(filename), std::vector<uint8_t>(n)};
    std::ifstream input(entry.path(), std::ios::binary);
    if (!input.read(reinterpret_cast<char*>(file.data.data()), n))
      throw std::runtime_error("Unreadable content index");
    out.push_back(std::move(file));
  }
  std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) { return a.name < b.name; });
  return true;
}
}  // namespace launcher

namespace gh::install {
namespace {
class Disc final : public launcher::SourceFiles {
 public:
  Disc(const Path& path, const iso::Image& image) : path_(path), reader_(path) {
    if (!reader_.ok()) throw std::runtime_error("Disc image is no longer readable");
    for (const auto& file : image.files) {
      auto name = lower(file.path);
      // All six retail libraries fit this budget. Keep the original
      // one-at-a-time behavior for larger input banks.
      if (name.starts_with("data/music/") && name.ends_with(".fsb.xen") &&
          file.size > (64u << 20)) workers_ = 0;
      lookup_.emplace(std::move(name), &file);
    }
  }
  unsigned workers() const { return workers_; }
  std::string Describe() const override { return path_.filename().string(); }
  bool Exists(std::string_view path) const override { return find(path) != nullptr; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    const auto* file = find(path);
    std::vector<uint8_t> bytes;
    if (!file || !reader_.ReadFile(*file, bytes)) return std::nullopt;
    return bytes;
  }
  std::optional<std::vector<uint8_t>> ReadRange(std::string_view path, uint64_t offset,
                                                size_t size) const override {
    const auto* file = find(path);
    if (!file || offset > file->size || size > file->size - offset) return std::nullopt;
    std::vector<uint8_t> bytes;
    if (!reader_.ReadFile({"", file->offset + offset, size}, bytes)) return std::nullopt;
    return bytes;
  }

 private:
  const iso::File* find(std::string_view path) const {
    const auto it = lookup_.find(lower(std::string(path)));
    return it == lookup_.end() ? nullptr : it->second;
  }
  Path path_;
  iso::Reader reader_;
  unsigned workers_ = 2;
  std::unordered_map<std::string, const iso::File*> lookup_;
};
}  // namespace

unsigned song_workers(const launcher::SourceFiles& source) {
  // Only the console disc adapter guarantees independent concurrent reads.
  const auto* disc = dynamic_cast<const Disc*>(&source);
  return disc ? disc->workers() : 0;
}

Tracklist identify(uint32_t id) {
  if (id == 0x415607E7) return {id, "Guitar Hero II", "imported-songs-gh2", 74, "gh2"};
  for (const auto& game : launcher::SourceGames()) {
    if (game.title_id != id) continue;
    // These two catalogs include non-playable rows. Only publish complete
    // retail libraries after filtering and converting all playable charts.
    const int count = game.game == launcher::SourceGame::kGh3 ? 73 :
                      game.game == launcher::SourceGame::kGha ? 42 : launcher::SongCount(game.game);
    return {id, game.name, launcher::SongFolderName(game.game), count, game.id};
  }
  return {id, "Unsupported disc", {}, 0, {}};
}

int convert(const Tracklist& game, const Path& path, const iso::Image& image,
            const Path& assets, const Path& staging, const Notify& notify) {
  const Disc disc(path, image);
  if (game.legacy()) return legacy::import_disc(disc, game, staging, notify);
  for (const auto& src : launcher::SourceGames()) {
    if (src.title_id != game.id) continue;
    const auto result = launcher::ImportSongs(src.game, disc, assets / "data", staging, {},
        [&](int done, int total) {
          notify({Kind::progress, game.name, std::to_string(done) + " of " +
                  std::to_string(total) + " songs", done * 100 / std::max(1, total)});
        });
    if (!result.songs || result.songs != game.songs)
      throw std::runtime_error("The disc did not yield a full tracklist");
    launcher::WriteImportVersions(staging, src.game, std::array{launcher::ImportKind::kSongs});
    return result.songs;
  }
  throw std::runtime_error("Unrecognized tracklist");
}

int convert_characters(const Tracklist& game, const Path& path, const iso::Image& image,
                       const Path& assets, const Path& staging, const Notify& notify) {
  const Disc disc(path, image);
  for (const auto& src : launcher::SourceGames()) {
    if (src.title_id != game.id) continue;
    launcher::ImportWhat what;
    what.characters = true;
    what.instruments = what.highways = what.songs = what.venues = false;
    int shown = -1;
    const auto result = launcher::ImportCharacters(src.game, disc, assets / "data/pak/archive",
        staging, {}, [&](int done, int total) {
          const int percent = std::clamp(done * 100 / std::max(1, total), 0, 100);
          if (shown == percent) return;
          shown = percent;
          notify({Kind::progress, game.name, "Converting characters", percent});
        }, nullptr, what);
    if (!result.ok) throw std::runtime_error(result.error);
    for (const auto& msg : result.skipped) notify({Kind::log, game.name, msg});
    if (!result.skipped.empty()) throw std::runtime_error("Incomplete character conversion. See boot.log.");
    return result.characters;
  }
  throw std::runtime_error("Unrecognized character disc");
}

Merge merge(const Path& home, const Path& assets, const Notify& notify) {
  const auto result = launcher::BuildDlcIndex(home, assets);
  notify({Kind::log, "Song index", result.summary});
  using State = launcher::DlcIndexResult::State;
  switch (result.state) {
    case State::kWritten: return Merge::staged;
    case State::kUnchanged: return Merge::current;
    case State::kNone: return Merge::unnecessary;
    default: throw std::runtime_error(result.summary);
  }
}
}  // namespace gh::install

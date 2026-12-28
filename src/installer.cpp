#include "gh/installer.h"
#include "gh/import_io.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace gh::install {
namespace fs = std::filesystem;
namespace {
struct Version { uint64_t size; uint32_t crc; };
struct Disc {
  Path path;
  uint32_t id;
  iso::Image image;
};

struct ImportTimer {
  using Clock = std::chrono::steady_clock;
  const Clock::time_point start = Clock::now();
  const ImportTraffic before = ImportOutput::traffic();

  void log(const Notify& notify, const char* game, const char* part) const {
    using namespace std::chrono;
    const auto after = ImportOutput::traffic();
    const auto elapsed = duration_cast<milliseconds>(Clock::now() - start).count();
    std::string detail = std::string(part) + " elapsed_ms=" + std::to_string(elapsed);
    // Only base and song imports use the bulk writer. Its calls can
    // overlap conversion, so these two timings are not additive.
    if (after.bytes > before.bytes) {
      detail += " bulk_bytes=" + std::to_string(after.bytes - before.bytes) +
                " write_ms=" + std::to_string(duration_cast<milliseconds>(after.writing - before.writing).count());
    }
    notify({Kind::log, game, std::move(detail)});
  }
};

void require(bool ok, const std::string& message) {
  if (!ok) throw std::runtime_error(message);
}

void directory(const Path& path) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (ec && status.type() != fs::file_type::not_found)
    throw fs::filesystem_error("Inspect folder", path, ec);
  require(!fs::is_symlink(status), "Cannot install through a symbolic link");
  if (!fs::is_directory(status)) fs::create_directory(path);
}

void staging_area(const Path& path) {
  // Only the reserved name inside .install can be cleaned up after interruption.
  require(!fs::is_symlink(path), "Unexpected link in the staging area");
  if (fs::exists(path)) {
    require(fs::is_directory(path), "A file occupies the staging directory");
    fs::remove_all(path);
  }
  require(fs::create_directory(path), "Cannot create staging folder");
}

void check_base(const Path& root, Version version) {
  const Path exe = root / "default.xex";
  require(fs::is_regular_file(exe) && fs::file_size(exe) == version.size,
          "Incomplete assets folder or unsupported default.xex");
  std::ifstream in(exe, std::ios::binary);
  std::vector<uint8_t> data(version.size);
  require(bool(in.read(reinterpret_cast<char*>(data.data()), data.size())) &&
          iso::Crc32(data.data(), data.size()) == version.crc && iso::XexTitleId(data) == kWarriors,
          "Warriors of Rock version mismatch. Expected CRC32 62201F03.");
  for (const auto* dir : {"data/pak", "data/music", "data/compressed/songs"}) {
    require(fs::is_directory(root / dir), "Missing Warriors of Rock folder " + std::string(dir));
  }
  for (const auto* file : {"qb.pak.xen", "qb.pab.xen", "qs.pak.xen"}) {
    require(fs::is_regular_file(root / "data/compressed/pak" / file),
            "Missing Warriors of Rock file " + std::string(file));
  }
}

// Identify by title ID, regardless of filename. Only new installs need the
// whole directory tree. Recheck the ID before using a reopened image.
Disc inspect(const Path& path, Version version, uint32_t expected = 0) {
  Disc disc{path, 0, {}};
  const auto read = expected ? iso::Read(path, disc.image) : iso::ReadRoot(path, disc.image);
  require(read != iso::Status::kNotXdvdfs, "Expected an Xbox 360 disc image");
  require(read == iso::Status::kOk, "Incomplete or damaged Xbox 360 image");
  auto& files = disc.image.files;
  const auto exe = std::find_if(files.begin(), files.end(), [](const auto& f) {
    return lower(f.path) == "default.xex";
  });
  require(exe != files.end() && exe->size <= (64u << 20), "Cannot read default.xex on the disc");
  auto header = *exe;
  if (!expected) header.size = std::min<uint64_t>(header.size, 64 * 1024);
  std::vector<uint8_t> bytes;
  require(iso::ReadFile(path, header, bytes), "Cannot read the disc title header");
  disc.id = iso::XexTitleId(bytes);
  if (!disc.id && header.size < exe->size && iso::ReadFile(path, *exe, bytes))
    disc.id = iso::XexTitleId(bytes);
  require(disc.id != 0, "Cannot identify the Xbox 360 title");
  if (!expected) return disc;
  require(disc.id == expected, "The disc changed during setup. Finish the upload and retry.");
  if (disc.id == kWarriors) {
    require(exe->size == version.size && iso::Crc32(bytes.data(), bytes.size()) == version.crc,
            "Warriors of Rock version mismatch. Expected CRC32 62201F03.");
    require(disc.image.total_bytes <= (10ull << 30), "Unexpected installed size");
  }
  return disc;
}

void install_base(const Path& home, const Disc& disc, Version version, const Notify& notify) {
  const auto stage = home / ".install/assets";
  const auto& image = disc.image;
  staging_area(stage);
  try {
    std::error_code space_error;
    const auto info = fs::space(stage, space_error);
    if (!space_error) require(info.available >= image.total_bytes, "Not enough space for the base game");
    auto child = [&](const std::string& name) {
      const auto path = stage / lower(name);
      require(path.string().size() < 1024, "Disc path too long");
      return path;
    };
    for (const auto& dir : image.directories) fs::create_directories(child(dir));
    iso::Reader input(disc.path);
    require(input.ok(), "Disc image is no longer readable");
    std::vector<uint8_t> buffer(ImportOutput::chunk);
    uint64_t done = 0;
    int shown = -1;
    for (const auto& file : image.files) {
      ImportOutput output(child(file.path));
      for (uint64_t remaining = file.size; remaining;) {
        const size_t bytes = std::min<uint64_t>(remaining, buffer.size());
        require(input.Read(file.offset + (file.size - remaining), buffer.data(), bytes), "Disc read failed");
        output.append({buffer.data(), bytes});
        done += bytes;
        remaining -= bytes;
        const int percent = static_cast<int>(done * 100 / image.total_bytes);
        if (percent != shown) {
          shown = percent;
          notify({Kind::progress, "Installing Warriors of Rock",
                  std::to_string(done >> 20) + " of " +
                  std::to_string(image.total_bytes >> 20) + " MiB", percent});
        }
      }
      output.finish();
    }
    check_base(stage, version);
    require(!fs::exists(home / "assets"), "The assets folder already exists");
    fs::rename(stage, home / "assets");
  } catch (...) {
    std::error_code ignored;
    fs::remove_all(stage, ignored);
    throw;
  }
}

void sync_index(const Path& home, const Notify& notify) {
  const auto live = content(home) / kIndex;
  const auto fresh = home / ".install" / kIndex;
  const auto backup = home / ".install/previous-index";
  for (const auto& p : {fresh, live, backup}) {
    require(!fs::is_symlink(p), "Unexpected link in the song library");
  }
  // Restore the previous aggregate if power was lost between renames.
  if (fs::exists(backup)) {
    if (!fs::exists(live)) fs::rename(backup, live);
    else fs::remove_all(backup);
  }
  const Merge state = merge(home, home / "assets", notify);
  if (state == Merge::current) return;
  if (fs::exists(live)) {
    require(fs::is_regular_file(live / "sources.txt"), "Unrecognized song index folder");
    fs::rename(live, backup);
  }
  try {
    if (state == Merge::staged) {
      require(fs::is_regular_file(fresh / "sources.txt"), "Missing song index");
      fs::rename(fresh, live);
    }
  } catch (...) {
    if (fs::exists(backup)) fs::rename(backup, live);
    throw;
  }
  if (fs::exists(backup)) fs::remove_all(backup);
}

bool regular(const Path& file, bool nonempty = true) {
  return !fs::is_symlink(file) && fs::is_regular_file(file) && (!nonempty || fs::file_size(file));
}

bool complete(const Path& pack, const Tracklist& game, bool characters) {
  if (fs::is_symlink(pack) || !fs::is_directory(pack)) return false;
  if (!characters)
    return game.legacy() ? regular(pack / "library.txt") : regular(pack / "songs.txt", false);
  auto archive = pack;
  for (auto* folder : {"files", "data", "pak", "archive"}) {
    archive /= folder;
    if (fs::is_symlink(archive) || !fs::is_directory(archive)) return false;
  }
  const auto stem = "cas_imported_" + game.source;
  return regular(pack / "mod.toml") && regular(archive / (stem + ".txt")) &&
         regular(archive / (stem + ".pak.xen")) && regular(archive / (stem + ".pab.xen"));
}

// Append only the new pack's name. Preserve PC mod order, BOM, comments
// and CRLF. A failed write must never truncate the previous enabled list.
void enable_pack(const Path& home, const std::string& folder) {
  const Path list = home / "userdata/Mods/enabled.txt";
  const Path fresh = home / ".install/enable-characters.txt";
  require(!fs::is_symlink(list) && !fs::is_symlink(fresh), "Unexpected mod list link");
  std::string text;
  if (fs::exists(list)) {
    require(regular(list, false) && fs::file_size(list) <= (1u << 20), "Unexpected mod list");
    std::ifstream in(list, std::ios::binary);
    text.resize(fs::file_size(list));
    require(bool(in.read(text.data(), text.size())), "Cannot read enabled.txt");
    std::istringstream lines(text);
    std::string line;
    while (std::getline(lines, line)) {
      if (line.starts_with("\xEF\xBB\xBF")) line.erase(0, 3);
      auto first = line.find_first_not_of(" \t\r");
      if (first != std::string::npos &&
          line.substr(first, line.find_last_not_of(" \t\r") + 1 - first) == folder) return;
    }
  }
  if (!text.empty() && text.back() != '\n') text += '\n';
  std::ofstream out(fresh, std::ios::binary);
  out << text << folder << '\n';
  out.close();
  require(out.good(), "Cannot enable character pack");
  fs::rename(fresh, list);
}

Result run(const Path& home, const Notify& notify, Version version,
           decltype(&convert) importer = convert, decltype(&convert_characters) cast = convert_characters) {
  Result result;
  auto warn = [&](std::string title, std::string text) {
    ++result.warnings;
    notify({Kind::warning, std::move(title), std::move(text)});
  };
  try {
    directory(home);
    notify({Kind::log, "Data folder ready", home.string()});
    const Path inbox = home / "isos";
    directory(inbox);
    directory(home / ".install");
    notify({Kind::log, "Reading ISO folder", inbox.string()});
    const Path assets = home / "assets";
    require(!fs::is_symlink(assets), "Unexpected assets link");
    std::vector<Path> paths;
    for (const auto& item : fs::directory_iterator(inbox)) {
      if (!item.is_symlink() && item.is_regular_file() &&
          lower(item.path().extension().string()) == ".iso") paths.push_back(item.path());
    }
    std::sort(paths.begin(), paths.end());
    notify({Kind::log, "ISO files found", std::to_string(paths.size())});
    std::vector<std::pair<Path, Tracklist>> extras;
    bool have_base = fs::exists(assets);
    if (have_base) check_base(assets, version);
    for (const auto& path : paths) {
      notify({Kind::log, "Checking ISO", path.filename().string()});
      try {
        const auto id = inspect(path, version).id;
        if (id == kWarriors) {
          if (!have_base) {
            const ImportTimer timer;
            install_base(home, inspect(path, version, id), version, notify);
            result.installed = have_base = true;
            timer.log(notify, "Warriors of Rock", "base");
          }
        } else {
          const auto game = identify(id);
          if (!game.source.empty()) extras.emplace_back(path, game);
          else notify({Kind::log, game.name, "Skipped - unsupported disc"});
        }
      } catch (const std::exception& e) {
        warn(path.filename().string(), e.what());
      }
    }
    if (!have_base) {
      notify({Kind::error, "Warriors of Rock required",
              "Put the Xbox 360 Warriors of Rock ISO in /data/ghwor/isos/ and press Cross."});
      return result;
    }
    for (const char* rel : {"userdata", "userdata/0000000000000000",
         "userdata/0000000000000000/41560883", "userdata/0000000000000000/41560883/00000002"})
      directory(home / rel);
    bool new_dlc = false;
    for (const auto& [path, game] : extras) {
      // Do not read the whole ISO when both installations are current.
      // In particular a v1.0.0 songs.txt says nothing about the cast.
      std::optional<Disc> disc;
      auto install_part = [&](bool characters) {
        const std::string folder = characters ? "imported-" + game.source : game.folder;
        const auto stage = home / ".install" / folder;
        const auto final = characters ? home / "userdata/Mods" / folder : game.song_path(home);
        bool staged = false;
        try {
          if (characters || game.legacy()) directory(final.parent_path());
          if (fs::exists(final) || fs::is_symlink(final)) {
            require(complete(final, game, characters), "Existing folder is incomplete. Move it aside to retry.");
            notify({Kind::log, game.name, characters ? "Characters already installed" : "Songs already installed"});
            return;
          }
          if (!disc) disc = inspect(path, version, game.id);
          staging_area(stage);
          staged = true;
          notify({Kind::progress, game.name, characters ? "Preparing characters" : "Preparing tracklist", 0});
          const auto convert_part = characters ? cast : importer;
          const ImportTimer timer;
          const int count = convert_part(game, disc->path, disc->image, assets, stage, notify);
          timer.log(notify, game.name, characters ? "characters" : "songs");
          require(count > 0 && (characters || count == game.songs) &&
                  complete(stage, game, characters), characters ? "Incomplete character pack" : "Incomplete tracklist");
          // On loss of power the engine ignores a listed pack with no files,
          // and the next ISO scan finishes the installation.
          if (characters) enable_pack(home, folder);
          fs::rename(stage, final);
          staged = false;
          if (characters) result.looks += count;
          else {
            new_dlc |= !game.legacy();
            result.songs += count;
            ++result.imported;
          }
          const char* detail = !characters ? " songs installed" :
                               count == 1 ? " character look installed" : " character looks installed";
          notify({Kind::log, game.name, std::to_string(count) + detail});
        } catch (const std::exception& e) {
          std::error_code ignored;
          if (staged && !fs::is_symlink(stage, ignored)) fs::remove_all(stage, ignored);
          warn(std::string(game.name) + (characters ? " characters" : " songs"), e.what());
        }
      };
      install_part(false);
      if (game.characters()) install_part(true);
    }
    try {
      if (new_dlc) notify({Kind::progress, "Updating Quickplay+", "Combining song indexes"});
      sync_index(home, notify);
    } catch (const std::exception& e) {
      warn("Song index incomplete", e.what());
    }
    result.ready = true;
  } catch (const fs::filesystem_error& e) {
    notify({Kind::log, "Filesystem detail", e.what()});
    notify({Kind::error, "File operation failed",
            e.path1().string() + " (" + std::to_string(e.code().value()) + ") " + e.code().message()});
  } catch (const std::exception& e) {
    notify({Kind::error, "Setup stopped", e.what()});
  }
  return result;
}
}  // namespace

Result prepare(const Path& home, const Notify& notify) {
  return run(home, notify, {kXexSize, kCrc});
}

#ifdef GH_INSTALL_TEST
// A tiny fake XEX for the synthetic test. No runtime version override ships.
Result prepare_fixture(const Path& home, const Notify& notify, uint64_t size, uint32_t crc,
                       decltype(&convert) importer, decltype(&convert_characters) cast) {
  return run(home, notify, {size, crc}, importer, cast);
}
#endif
}  // namespace gh::install

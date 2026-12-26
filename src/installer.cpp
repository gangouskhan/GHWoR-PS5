#include "gh/installer.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <memory>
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
    // Stream the disc once. Never allocate an entire multi-gigabyte image.
    using File = std::unique_ptr<std::FILE, decltype(&std::fclose)>;
    File input(std::fopen(disc.path.c_str(), "rb"), &std::fclose);
    require(bool(input), "Disc image is no longer readable");
    std::vector<uint8_t> buffer(1024 * 1024);
    uint64_t done = 0;
    int shown = -1;
    for (const auto& file : image.files) {
      File output(std::fopen(child(file.path).c_str(), "wb"), &std::fclose);
      require(bool(output), "Cannot create game files. Check storage and write access.");
      require(fseeko(input.get(), static_cast<off_t>(file.offset), SEEK_SET) == 0,
              "Cannot seek in the disc image");
      for (uint64_t remaining = file.size; remaining;) {
        const size_t bytes = std::min<uint64_t>(remaining, buffer.size());
        require(std::fread(buffer.data(), 1, bytes, input.get()) == bytes, "Disc read failed");
        require(std::fwrite(buffer.data(), 1, bytes, output.get()) == bytes,
                "Write failed. Check free space.");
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
      require(std::fclose(output.release()) == 0, "Cannot finish writing. Check free space.");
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

Result run(const Path& home, const Notify& notify, Version version,
           decltype(&convert) importer = convert) {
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
            install_base(home, inspect(path, version, id), version, notify);
            result.installed = have_base = true;
          }
        } else {
          const auto game = identify(id);
          if (game.songs > 0) extras.emplace_back(path, game);
          else notify({Kind::log, game.name, "Skipped - no song import for this disc"});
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
    for (const auto& [path, game] : extras) {
      const auto final = content(home) / game.folder;
      const auto stage = home / ".install" / game.folder;
      if (fs::exists(final) || fs::is_symlink(final)) {
        if (fs::is_directory(final) && !fs::is_symlink(final) && fs::is_regular_file(final / "songs.txt"))
          notify({Kind::log, game.name, "Already imported"});
        else warn(game.name, "Existing package is incomplete. Move it aside to retry.");
        continue;
      }
      bool staged = false;
      try {
        const Disc disc = inspect(path, version, game.id);
        staging_area(stage);
        staged = true;
        notify({Kind::progress, game.name, "Preparing tracklist", 0});
        const int songs = importer(game, disc.path, disc.image, assets, stage, notify);
        require(songs == game.songs && fs::is_regular_file(stage / "songs.txt"),
                "Incomplete tracklist");
        fs::rename(stage, final);
        result.songs += songs;
        ++result.imported;
        notify({Kind::log, game.name, std::to_string(songs) + " songs installed"});
      } catch (const std::exception& e) {
        std::error_code ignored;
        if (staged && !fs::is_symlink(stage, ignored)) fs::remove_all(stage, ignored);
        warn(game.name, e.what());
      }
    }
    try {
      if (result.imported) notify({Kind::progress, "Updating Quickplay+", "Combining song indexes"});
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
                       decltype(&convert) importer) {
  return run(home, notify, {size, crc}, importer);
}
#endif
}  // namespace gh::install

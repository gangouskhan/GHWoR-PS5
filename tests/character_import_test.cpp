// The shipping GXNova adapter and archive codec with in-memory fixture data.
#include "character_import.h"
#include "gh_formats.h"

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <set>
#include <string>

namespace {
using namespace launcher;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

struct Fixture final : SourceFiles {
  std::set<std::string> paths;
  bool Exists(std::string_view p) const override { return paths.contains(std::string(p)); }
  std::optional<Bytes> Read(std::string_view p) const override {
    if (!Exists(p)) return std::nullopt;
    return Bytes(64, 0);
  }
  std::optional<Bytes> ReadRange(std::string_view, uint64_t, size_t) const override { return std::nullopt; }
  std::string Describe() const override { return "test"; }
};

void check_disc_paths(const fs::path& staging) {
  Fixture disc;
  disc.paths = {"DATA/COMPRESSED/ZONES/global.pak.xen", "DATA/COMPRESSED/PAK/Axel_1.pak.xen"};
  assert(!HasGame(disc, SourceGame::kGh3));
  disc.paths.insert("DATA/COMPRESSED/PAK/Slash_1.pak.xen");
  assert(HasGame(disc, SourceGame::kGh3) && !HasGame(disc, SourceGame::kGha));
  disc.paths.erase("DATA/COMPRESSED/PAK/Slash_1.pak.xen");
  disc.paths.insert("DATA/COMPRESSED/PAK/JoeP_1.pak.xen");
  assert(!HasGame(disc, SourceGame::kGh3) && HasGame(disc, SourceGame::kGha));
  assert(PackFolderName(SourceGame::kGh3) == "imported-gh3");
  assert(DefinitionsPath(staging, SourceGame::kGha) == staging / "files/data/pak/archive/cas_imported_gha.txt");
  Fixture smash;
  smash.paths = {"DATA/PAK/CAS/cas_full_parts.pak.xen", "DATA/COMPRESSED/PAK/global_rag_skel.pak.xen"};
  assert(HasGame(smash, SourceGame::kGhsh));
  assert(PackFolderName(SourceGame::kGhsh) == "imported-ghsh");
  assert(DefinitionsPath(staging, SourceGame::kGhsh) == staging / "files/data/pak/archive/cas_imported_ghsh.txt");
  smash.paths.insert("DATA/COMPRESSED/SONGS/BossTed_song.pak.xen");
  assert(!HasGame(smash, SourceGame::kGhsh));

  ImportWhat what;
  what.instruments = what.venues = what.highways = what.songs = false;
  auto attempt = [&] {
    return ImportCharacters(SourceGame::kGha, disc, staging / "missing", staging, {}, {}, nullptr, what);
  };
  const auto missing = attempt();
  assert(!missing.ok && missing.error.find("cas_pieces") != std::string::npos);
  assert(fs::is_empty(staging));
  std::ofstream(staging / "mod.toml") << "keep";
  const auto existing = attempt();
  assert(!existing.ok && existing.error.find("staging") != std::string::npos);
  assert(fs::file_size(staging / "mod.toml") == 4);
}

void check_archive(const fs::path& pack) {
  // Cross the 512 KiB chunk boundary and read two files in reverse order.
  const auto defs = DefinitionsPath(pack, SourceGame::kGh3);
  fs::create_directories(defs.parent_path());
  std::ofstream(defs) << "[character]\nid=fixture\ngroup=demo\nmesh=models\\demo\n"
                         "[character]\nid=hidden\nsong_only=1\n[song]\nid=song\n";
  const auto looks = ReadImportedLooks(defs);
  assert(looks.size() == 1 && looks[0].id == "fixture" && looks[0].group == "demo");
  auto pak = defs, pab = defs;
  pak.replace_extension(".pak.xen");
  pab.replace_extension(".pab.xen");
  Bytes skin(512 * 1024 + 97), tex(64, 0xab);
  for (size_t i = 0; i < skin.size(); ++i) skin[i] = static_cast<uint8_t>(i * 7);
  {
    std::ofstream data(pab, std::ios::binary);
    gh::ArchiveWriter writer(data);
    writer.Add("models\\demo.skin", skin);
    writer.Add("models\\demo.tex", tex);
    const auto index = writer.Index();
    std::ofstream(pak, std::ios::binary).write(reinterpret_cast<const char*>(index.data()), index.size());
  }
  gh::ArchiveReader reader;
  assert(reader.Open(pak, pab));
  assert(reader.Read(looks[0].mesh + ".tex") == tex);
  assert(reader.Read(looks[0].mesh + ".skin") == skin);
  assert(!reader.Read("absent"));
  fs::resize_file(pab, fs::file_size(pab) - 1);
  assert(!reader.Read(looks[0].mesh + ".tex"));
}
}  // namespace

int main() {
  char work[] = "/tmp/ghwor-character-XXXXXX";
  assert(mkdtemp(work));
  check_disc_paths(work);
  check_archive(work);
  fs::remove_all(work);
}

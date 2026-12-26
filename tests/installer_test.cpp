// All files and identifiers in this test are synthetic. No console, game,
// recordings or note data are required to exercise the install and merge.
#include "gh/installer.h"
#include "gh_qb_files.h"

#include <algorithm>
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <set>
#include <unistd.h>

namespace gh::install {
Result prepare_fixture(const Path&, const Notify&, uint64_t, uint32_t, decltype(&convert) = convert);
}

namespace {
namespace fs = std::filesystem;
using namespace gh::install;
using namespace launcher::ghqb;
using gh::Key;
using Value = std::shared_ptr<qb::Value>;

void write(const Path& file, const Bytes& data) {
  fs::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(data.data()), data.size());
  out.close();
  assert(out);
}
Bytes read(const Path& file) {
  std::ifstream in(file, std::ios::binary);
  assert(in);
  return Bytes(std::istreambuf_iterator<char>(in), {});
}
Value word(uint32_t n) {
  auto v = std::make_shared<qb::Value>();
  v->word = n;
  return v;
}
Value list(std::initializer_list<uint32_t> names) {
  auto v = word(0);
  v->array_type = 0x0d;
  for (auto name : names) v->elems.push_back(word(name));
  return v;
}
const uint32_t kNames = Key("test_names");

Bytes base_pab() {
  auto sources = word(0), source = word(0);
  source->comps = {{0x0d, Key("list"), word(kNames)}};
  sources->array_type = 0x0a;
  sources->elems.push_back(source);
  return QbFile(1200, {{Key("gh_songlist"), 0x0c, sources, {}}, {kNames, 0x0c, list({41}), {}}});
}
Bytes index_pak(std::initializer_list<uint32_t> names) {
  Entry e;
  e.kind = Key(".qb");
  e.full = 1222;
  e.data = QbFile(e.full, {{kNames, 0x0c, list(names), {}}});
  return WritePak({e});
}

void le(Bytes& b, size_t pos, uint32_t n) {
  for (int i = 0; i < 4; ++i) b.at(pos + i) = static_cast<uint8_t>(n >> (i*8));
}
Bytes header(uint32_t id) {
  Bytes xex(64);
  std::memcpy(xex.data(), "XEX2", 4);
  gh::PutBE32(xex, 0x14, 1);
  gh::PutBE32(xex, 0x18, 0x40006);
  gh::PutBE32(xex, 0x1c, 32);
  gh::PutBE32(xex, 44, id);
  return xex;
}
void disc(const Path& target, uint32_t title) {
  constexpr size_t sector = 2048;
  Bytes image(44 * sector);
  auto copy = [&](int at, const Bytes& contents) {
    assert(contents.size() <= sector);
    std::copy(contents.begin(), contents.end(), image.begin() + at * sector);
  };
  for (auto offset : {0, 0x7ec})
    std::memcpy(image.data() + 32*sector + offset, "MICROSOFT*XBOX*MEDIA", 20);
  le(image, 32*sector + 20, 34);
  le(image, 32*sector + 24, sector);
  auto entry = [&](int dir, int i, const char* name, int start, size_t size, bool more, bool folder) {
    const size_t at = dir * sector + i*64;
    if (more) le(image, at, uint32_t((i + 1) * 16) << 16);
    le(image, at + 4, start);
    le(image, at + 8, size);
    image.at(at + 12) = folder ? 16 : 0;
    image.at(at + 13) = std::strlen(name);
    std::memcpy(&image.at(at+14), name, std::strlen(name));
  };
  entry(34, 0, "DATA", 35, sector, true, true);
  entry(34, 1, "Default.XEX", 38, 64, false, false);
  entry(35, 0, "compressed", 36, sector, true, true);
  entry(35, 1, "MuSic", 0, 0, true, true);
  entry(35, 2, "PAK", 0, 0, false, true);
  entry(36, 0, "PAK", 37, sector, true, true);
  entry(36, 1, "SONGS", 0, 0, false, true);
  const auto pab = base_pab();
  Bytes index(64);
  gh::PutBE32(index, 0, Key(".qb"));
  gh::PutBE32(index, 8, pab.size());
  gh::PutBE32(index, 16, 1200);
  entry(37, 0, "QB.PAK.XEN", 39, index.size(), true, false);
  entry(37, 1, "qb.pab.xen", 40, pab.size(), true, false);
  entry(37, 2, "qs.pak.xen", 41, 8, false, false);
  copy(38, header(title)); copy(39, index); copy(40, pab);
  write(target, image);
}

struct Temp {
  char path[64] = "/tmp/ghwor-install-XXXXXX";
  Temp() { assert(mkdtemp(path)); }
  ~Temp() { fs::remove_all(path); }
};

// Only the song converter is simulated here. Scan the image, check the
// selected title, stage, publish and merge through the normal installer.
int synthetic_pack(const Tracklist& game, const Path& source, const iso::Image& image,
                   const Path& assets, const Path& staging, const Notify&) {
  assert(fs::is_regular_file(source) && !image.files.empty());
  assert(fs::is_regular_file(assets / "default.xex"));
  assert(staging == assets.parent_path() / ".install" / game.folder);
  assert(!fs::exists(content(assets.parent_path()) / game.folder));
  if (game.id == 0x4156081A) {
    assert(game.songs == 86);
    write(staging / "cdl101_text.pak.xen", index_pak({42, 43}));
  } else {
    assert(game.id == 0x41560840 && game.songs == 85);
    write(staging / "cdl102_text.pak.xen", index_pak({43, 44}));
  }
  write(staging / "songs.txt", {});
  return game.songs;
}
}  // namespace

int main() {
  Temp temp;
  const Path root = temp.path, home = root / "data/ghwor", inbox = home / "isos";
  const Path app = root / "data/homebrew/PPSA98683";
  fs::create_directories(app / "isos");
  disc(app / "isos/old.iso", kWarriors);  // never read the previous layout
  fs::create_directories(root / "download0/ghwor/isos");
  disc(root / "download0/ghwor/isos/old.iso", kWarriors);
  std::vector<Event> events;
  auto note = [&](const Event& e) { events.push_back(e); };
  const auto xex = header(kWarriors);
  const auto crc = iso::Crc32(xex.data(), xex.size());
  auto run = [&] { return prepare_fixture(home, note, xex.size(), crc); };
  assert(!run().ready && fs::is_directory(inbox));
  assert(!fs::exists(home / "assets") && events.back().detail.find("/data/ghwor/isos/") != std::string::npos);
  assert(std::none_of(events.begin(), events.end(), [](auto& e){ return e.title == "Checking ISO"; }));
  write(home / "ghwor.toml", {1,2,3});
  write(home / "ghwor_options.toml", {4,5,6});
  const Path marker = inbox / "UPLOAD ISOS HERE";
  write(marker, {});
  const auto empty = prepare(home, note);
  assert(!empty.ready && !empty.warnings && fs::file_size(marker) == 0);
  // Identifying other titles never triggers a failed-import warning, a
  // conversion or a character pack. The base game is still required.
  disc(inbox / "B.iso", 0x415607E7);
  disc(inbox / "arbitrary.ISO", 0x415607F7);
  disc(inbox / "C.iso", 0x41560819);
  const auto untouched = read(inbox / "arbitrary.ISO");
  events.clear();
  const auto ignored = run();
  assert(!ignored.ready && !ignored.warnings && !ignored.imported && !ignored.songs);
  assert(events.back().title == "Warriors of Rock required");
  assert(std::count_if(events.begin(), events.end(), [](const Event& e) {
    return e.kind == Kind::log && e.detail.starts_with("Skipped - no song import");
  }) == 3);
  assert(!fs::exists(content(home)));
  disc(inbox / "z.anyname.ISO", kWarriors);
  disc(inbox / "bad.iso.partial", kWarriors);
  // The public game entry must reject the test executable.
  assert(!prepare(home, note).ready && !fs::exists(home / "assets"));
  disc(inbox / "A.iso", 0x41560840);  // valid ID, deliberately missing track data
  events.clear();
  const auto first = run();
  assert(first.ready && first.installed && first.warnings == 1 && !first.imported);
  assert(std::any_of(events.begin(), events.end(), [](const Event& e) {
    return e.kind == Kind::log && e.title == "ISO files found" && e.detail == "5";
  }));
  assert(read(home / "assets/default.xex") == xex);
  assert(read(home / "assets/data/compressed/pak/qb.pab.xen") == base_pab());
  assert(fs::is_directory(home / "assets/data/music"));
  assert(!fs::exists(content(home) / "imported-songs-gh5"));
  assert(!fs::exists(home / ".install/imported-songs-gh5"));
  assert(fs::exists(inbox / "z.anyname.ISO"));
  assert(fs::file_size(marker) == 0);
  for (uint32_t id : {0x4156081Au, 0x41560830u, 0x4156083Eu, 0x4156083Du, 0x41560840u, 0x4156085Cu}) {
    auto profile = identify(id);
    assert(profile.songs > 0 && profile.folder.starts_with("imported-songs-"));
    std::cout << profile.name << " " << profile.songs << "\n";
  }
  assert(!identify(0x415607F7).songs && !identify(0x415607E7).songs);
  // Add a pack before the base ISO in filename order, then add a second
  // without the base ISO. The same title appearing twice must import once.
  const Path a = content(home) / "imported-songs-ghwt", b = content(home) / "imported-songs-gh5";
  fs::remove(inbox / "A.iso");
  assert(!run().warnings && fs::is_empty(content(home)));
  assert(read(inbox / "arbitrary.ISO") == untouched);
  write(inbox / "truncated.iso", {1,2,3});
  assert(run().warnings == 1);  // Unreadable images still get real errors.
  fs::remove(inbox / "truncated.iso");
  fs::remove_all(home / "assets");
  disc(inbox / "01.iso", 0x4156081A);
  disc(inbox / "02.iso", 0x4156081A);
  auto import = [&] { return prepare_fixture(home, note, xex.size(), crc, synthetic_pack); };
  const auto single = import();
  assert(single.ready && single.installed && single.songs == 86 && single.imported == 1);
  assert(!single.warnings && fs::exists(a / "songs.txt") && !fs::exists(content(home) / kIndex));
  fs::remove(inbox / "z.anyname.ISO");
  disc(inbox / "A.iso", 0x41560840);
  const auto second = import();
  for (const auto& e : events) if (e.kind != Kind::progress) std::cerr << e.title << " " << e.detail << "\n";
  assert(second.ready && !second.installed && second.warnings == 0 && second.imported == 1);
  assert(second.songs == 85 && fs::exists(b / "songs.txt"));
  assert(!run().imported);
  assert(read(inbox / "arbitrary.ISO") == untouched);
  for (const char* ignored_name : {"B.iso", "arbitrary.ISO", "C.iso"})
    fs::remove(inbox / ignored_name);
  const auto index = content(home) / kIndex;
  const auto text = index / "cdl2147483647_text.pak.xen";
  const auto merged = read(text);
  std::vector<uint32_t> names;
  for (const auto& e : ReadPak(merged)) {
    if (e.kind != Key(".qb")) continue;
    for (auto& item : ReadQbItems(e.data, gh::BE32(e.data, 0x24))) {
      if (item.key == kNames) for (auto& v : item.value->elems) names.push_back(v->word);
    }
  }
  assert((names == std::vector<uint32_t>{41, 42, 43, 44}));
  fs::remove(inbox / "01.iso");
  fs::remove(inbox / "02.iso");
  fs::remove(inbox / "A.iso");
  // Interrupted rename while replacing the combined index.
  fs::rename(index, home / ".install/previous-index");
  fs::rename(inbox, root / "older-inbox");  // installed title also works without the inbox
  events.clear();
  assert(run().ready);
  assert(read(text) == merged && !fs::exists(home / ".install/previous-index"));
  assert(std::any_of(events.begin(), events.end(), [](auto& e) { return e.detail.starts_with("unchanged"); }));
  // A failed index update must keep the last working aggregate.
  write(b / "cdl102_text.pak.xen", {});
  assert(run().warnings == 1 && read(text) == merged);
  fs::remove_all(b);
  assert(run().ready && !fs::exists(index));
  assert(fs::exists(a / "cdl101_text.pak.xen"));
  assert(fs::is_directory(inbox) && fs::is_empty(inbox));
  assert(read(home / "ghwor.toml") == Bytes({1,2,3}));
  assert(read(home / "ghwor_options.toml") == Bytes({4,5,6}));
  assert(!fs::exists(app / "userdata") && !fs::exists(app / "assets"));
  const auto broken = root / "conflict";
  write(broken, {1});
  assert(!prepare(broken, note).ready && events.back().kind == Kind::error);
  assert(events.back().detail.find("conflict") != std::string::npos && read(broken) == Bytes({1}));
  std::cout << "Direct data layout, recovery, extra-disc handling, merged lists and repeat launch passed.\n";
}

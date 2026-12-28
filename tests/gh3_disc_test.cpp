// Synthetic little disc catalog. No audio or song files are needed.
#include "gh/gh3_disc.h"
#include "gh/legacy.h"
#include "gh/song_jobs.h"
#include "fixture/fsb.h"
#include "gh_formats.h"
#include "gh_qb_files.h"
#include "song_import.h"

#include <cassert>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <stdexcept>

using namespace gh;
using namespace gh::legacy;
using namespace launcher;
using ghqb::Bytes;

namespace {
struct Source final : SourceFiles {
  std::map<std::string, Bytes> files;
  bool Exists(std::string_view name) const override { return files.contains(std::string(name)); }
  std::optional<Bytes> Read(std::string_view name) const override {
    if (name.ends_with(".fsb.xen")) assert(!files.at(std::string(name)).empty());
    auto it = files.find(std::string(name));
    if (it == files.end()) return {};
    return it->second;
  }
  std::optional<Bytes> ReadRange(std::string_view, uint64_t, size_t) const override { return {}; }
  std::string Describe() const override { return "fixture"; }
};

struct Qb {
  uint32_t file;
  Bytes data = Bytes(28);
  explicit Qb(const std::string& name) : file(Key(name)) { data[8] = 0x1c; }
  uint32_t at() const { return uint32_t(data.size()); }
  void words(std::initializer_list<uint32_t> list) {
    for (uint32_t n : list) AppendBE32(data, n);
  }
  void item(uint32_t type, const std::string& name) {
    words({0x200000 | type << 8, Key(name), file, at() + 20, 0});
  }
  void text(std::u16string_view s) {
    for (auto c : s) {
      data.push_back(uint8_t(c >> 8));
      data.push_back(uint8_t(c));
    }
    data.resize(Align(at() + 2, 4));
  }
  void array(const std::string& name, std::initializer_list<uint32_t> values) {
    item(12, "fixture_" + name);
    words({0x10100, uint32_t(values.size()), at() + 12});
    words(values);
  }
  void row(const std::string& name, std::initializer_list<uint32_t> values) {
    item(12, "fixture_" + name);
    words({0x10c00, 1, at() + 12, 0x10100, uint32_t(values.size()), at() + 24});
    words(values);
  }
  ghqb::Entry entry() {
    PutBE32(data, 4, at());
    ghqb::Entry e;
    e.full = file;
    e.kind = Key(".qb");
    e.data = data;
    return e;
  }
};

constexpr char chart[] = "data/compressed/songs/fixture_song.pak.xen";
constexpr char directory[] = "data/music/fixture.dat.xen";
Source disc(bool coop, bool stale = false, bool broken = false) {
  Source src;
  Qb catalog("scripts\\guitar\\songlist.qb"), labels("songs\\fixture.mid_text.qb");
  catalog.item(10, "permanent_songlist_props");
  catalog.words({0x100, catalog.at() + 8});
  auto add = [&](std::string name, bool more) {
    const auto row = catalog.at();
    catalog.words({0x8a0000, Key(name), row + 16, 0, 0x100, row + 24});
    catalog.words({0x830000, Key("name"), catalog.at() + 16, 0});
    const auto next = catalog.at() - 4;
    catalog.data.insert(catalog.data.end(), name.begin(), name.end());
    catalog.data.resize(Align(catalog.at() + 1, 4));
    PutBE32(catalog.data, next, catalog.at());
    auto field = [&](const char* key, std::u16string_view text) {
      const auto at = catalog.at();
      catalog.words({0x840000, Key(key), at + 16, 0});
      catalog.text(text);
      PutBE32(catalog.data, at + 12, catalog.at());
    };
    field("title", u"Tést");
    field("artist", u"Fixture");
    field("year", u", 2001");
    catalog.words({0x8d0000, Key("singer"), Key("female"), coop ? catalog.at() + 16 : 0});
    if (coop) catalog.words({0x8d0000, 0, Key("use_coop_notetracks"), 0});
    if (more) PutBE32(catalog.data, row + 12, catalog.at());
  };
  if (stale) {
    add("absent", true);
    // Both non-gameplay entries have real files on Aerosmith. Existence
    // alone must not turn either into a track or trigger a bank read.
    add("TimRappTest", true);
    add("KingsAndQueensCredits", true);
    for (std::string id : {"timrapptest", "kingsandqueenscredits"}) {
      src.files["data/compressed/songs/" + id + "_song.pak.xen"] = {1};
      src.files["data/music/" + id + ".fsb.xen"] = {1};
    }
  }
  add("tutorial_1", true);
  add("synctest", true);
  add("Fixture", false);
  labels.item(4, "label");
  labels.text(u"Test section");
  auto pak = ghqb::WritePak({catalog.entry(), labels.entry()});
  src.files["data/compressed/pak/qb.pak.xen"] = Deflate(std::span(pak).first(4096));
  src.files["data/compressed/pak/qb.pab.xen"] = Deflate(std::span(pak).subspan(4096));

  // Deliberately permuted sample slots so hard-coded bank order fails.
  const std::array<std::string, 7> slots =
      {"preview", "song", "rhythm", "guitar", "coop_rhythm", "coop_guitar", "coop_song"};
  auto& dat = src.files[directory];
  AppendBE32(dat, slots.size());
  AppendBE32(dat, 12345);
  for (size_t i = 0; i < slots.size(); ++i) {
    AppendBE32(dat, Key("fixture_" + slots[i]));
    AppendBE32(dat, i);
    dat.resize(dat.size() + 12);
  }
  src.files["data/music/fixture.fsb.xen"] = {};

  Qb notes("songs\\fixture.mid.qb");
  notes.array("fretbars", {0, 500, 1000, 1500, 2000, 2500, 3000, 3500, 4000, 4500});
  notes.row("timesig", {0, 4, 4});
  notes.item(12, "fixture_markers");
  notes.words({0x10a00, 1, notes.at() + 12, 0x100, notes.at() + 20});
  notes.words({0x810000, Key("time"), 0, notes.at() + 16, 0x9a0000, Key("marker"), Key("label"), 0});
  notes.row("drums_notes", {200, 48, 10});
  for (bool bass : {false, true}) {
    const std::string part = coop ? (bass ? "rhythmcoop_" : "guitarcoop_") : (bass ? "rhythm_" : "");
    for (std::string d : {"easy", "medium", "hard", "expert"}) {
      notes.array("song_" + part + d, {500, 80, 1, 600, 40, 2, 700, 40, 36, 1500, 400, 3});
      notes.row(part + d + "_star", {500, 350, 3});
    }
  }
  if (broken) PutBE32(notes.data, 28 + 12, 0xfffffffcu);
  src.files[chart] = Deflate(ghqb::WritePak({notes.entry()}));
  return src;
}

void rejects(auto fn) {
  try { fn(); }
  catch (const std::runtime_error&) { return; }
  assert(false);
}
}  // namespace

int main() {
  for (bool coop : {false, true}) {
    auto src = disc(coop);
    assert(gh::install::song_workers(src) == 0);
    const auto list = gh3_list(src, false);
    assert(list.size() == 1);
    const auto& song = list.front();
    assert(song.key == "fixture" && song.artist == "Fixture" && song.title == "Tést" &&
           song.year == "2001" && song.female && song.coop == coop && song.bank_bytes == 12345);
    assert(song.preview == 0 && song.guitar == (coop ? 5 : 3) && song.rhythm == (coop ? 4 : 2) &&
           song.backing == (coop ? 6 : 1));
    const auto out = gh3_chart(src, song, "test_id");
    assert(out.id == "test_id" && out.sections.at("fretbar").data.size() == 40);
    assert(out.section_names.size() == 1 && out.section_names[0] == u"Test section");
    assert(!out.show.drums.empty() && !out.show.cuts.empty());
    for (std::string part : {"guitar", "bass"}) {
      for (std::string d : {"easy", "medium", "hard", "expert"}) {
        const auto& values = out.sections.at(part + d + "instrument").data;
        assert(values.size() == 32 && BE32(values, 0) == 500);
        assert(values[6] == 1 && values[14] == 66 && values[22] == 4 && values[30] == 3);
        assert(BE16(values, 28) == 400);
        assert(out.sections.at(part + d + "starpower").data.size() == 6);
      }
    }
    assert(PakEntries(CustomSongPak(out)).size() == 9);
    PutBE32(src.files.at(directory), 8 + 20 + 4, 0);
    rejects([&] { gh3_list(src, false); });
    rejects([&] { gh3_chart(disc(coop, false, true), song, "bad"); });
  }
  auto src = disc(false, true);
  assert(gh3_list(src, true).size() == 1);
  rejects([&] { gh3_list(src, false); });
  // Exercise a complete Aerosmith-style import, including the stale catalog
  // row and the actual public audio decoder. No game content in the fixture.
  namespace fs = std::filesystem;
  auto temp = (fs::temp_directory_path() / "gh-early-XXXXXX").string();
  assert(mkdtemp(temp.data()));
  const fs::path stage(temp);
  auto& bank = src.files.at("data/music/fixture.fsb.xen");
  bank = pcm_bank(7, 120000);
  PutBE32(src.files.at(directory), 4, bank.size());
  auto game = install::identify(0x41560819);
  assert(game.source == "gha" && game.characters() && game.songs == 42);
  rejects([&] { import_disc(src, game, stage, [](const auto&) {}); });
  for (const auto& file : fs::directory_iterator(stage))
    assert(file.path().filename() == "library.txt" && file.file_size() == 0);
  // The synthetic disc has just one playable track.
  game.songs = 1;
  int percent = 0;
  assert(import_disc(src, game, stage, [&](const auto& e) { percent = e.percent; }) == 1);
  assert(percent == 100);
  std::ifstream library(stage / "library.txt");
  std::string manifest(std::istreambuf_iterator<char>{library}, {});
  assert(manifest.starts_with("[song]\nid=gha_") && manifest.contains("\nsource=gha\n"));
  assert(manifest.contains("\ntitle=Tést\n") && manifest.contains("\nartist=Fixture\n"));
  assert(manifest.contains("\nrate=24000\nframes=120000\nduration=5\n"));
  assert(manifest.contains("\nfsb_stem=preview|1|") && manifest.contains("\nfsb_stem=guitar|4|"));
  const auto id = manifest.substr(manifest.find("gha_"), 12);
  assert(fs::file_size(stage / (id + ".fsb.xen")) == bank.size());
  assert(fs::file_size(stage / (id + "_song.pak.xen")) > 0);
  fs::remove_all(stage);
  src.files.erase(chart);
  rejects([&] { gh3_list(src, true); });
}

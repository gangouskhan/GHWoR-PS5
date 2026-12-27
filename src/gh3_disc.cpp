// GH III-era Xbox 360 disc song metadata and QB charts. All names, timing,
// audio mappings and section labels come from the selected disc at import.
#include "gh/gh3_disc.h"
#include "gh_formats.h"
#include "gh_qb_files.h"
#include "song_import.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <unordered_map>
#include <utility>

namespace gh::legacy {
namespace {
using launcher::ghqb::Bytes;
using launcher::ghqb::Span;
using launcher::ghqb::QbItems;
using launcher::CustomSection;
using launcher::SourceFiles;

void check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

Bytes read(const SourceFiles& files, const std::string& path, size_t limit) {
  auto data = files.Read(path);
  if (!data || data->empty() || data->size() > limit)
    throw std::runtime_error("Unreadable GH III-era disc file: " + path);
  return std::move(*data);
}

Bytes unpack(const SourceFiles& files, const std::string& path) {
  auto data = Inflate(read(files, path, 16u << 20));
  check(!data.empty() && data.size() <= (32u << 20), "Invalid disc song archive");
  return data;
}

std::u16string text16(Span file, size_t p, bool wide) {
  std::u16string out;
  const size_t step = wide ? 2 : 1;
  for (; p + step <= file.size() && out.size() < 512; p += step) {
    char16_t c = wide ? BE16(file, p) : file[p];
    if (!c) return out.starts_with(u"\\L") ? out.substr(2) : out;
    // Metadata ends up in a line-oriented library.
    if (c < 32) c = u' ';
    out.push_back(c);
  }
  throw std::runtime_error("Invalid disc song text");
}

std::string utf8(std::u16string_view text) {
  std::string out;
  for (size_t i = 0; i < text.size(); ++i) {
    uint32_t u = text[i];
    if (u >= 0xd800 && u < 0xdc00 && i + 1 < text.size() &&
        text[i + 1] >= 0xdc00 && text[i + 1] < 0xe000)
      u = 0x10000 + ((u - 0xd800) << 10) + (text[++i] - 0xdc00);
    else if (u >= 0xd800 && u < 0xe000) u = 0xfffd;
    if (u < 0x80) {
      out.push_back(char(u));
      continue;
    }
    const int shift = u < 0x800 ? 6 : u < 0x10000 ? 12 : 18;
    out.push_back(char((shift == 6 ? 0xc0 : shift == 12 ? 0xe0 : 0xf0) | (u >> shift)));
    for (int n = shift - 6; n >= 0; n -= 6) out.push_back(char(0x80 | ((u >> n) & 63)));
  }
  return out;
}

// Early QB structs use 008T0000 for each field type. Other compiler
// versions use 0001TT00. Offsets are relative to the containing QB.
struct Field { uint32_t type, name, word; };
std::vector<Field> fields(Span file, size_t p, size_t limit = 64) {
  check(p + 8 <= file.size() && BE32(file, p) == 0x100, "Invalid song property table");
  std::vector<Field> out;
  p = BE32(file, p + 4);
  while (p) {
    check(p + 16 <= file.size() && out.size() < limit, "Invalid song property");
    const uint32_t t = BE32(file, p);
    out.push_back({(t & 0x800000) ? (t >> 16) & 0x7f : (t >> 8) & 0xff,
                   BE32(file, p + 4), BE32(file, p + 8)});
    const uint32_t next = BE32(file, p + 12);
    check(!next || next >= p + 16, "Invalid song property link");
    p = next;
  }
  return out;
}

std::string chartPath(const std::string& key) {
  return "data/compressed/songs/" + key + "_song.pak.xen";
}

Gh3Song properties(Span table, uint32_t offset) {
  Gh3Song song;
  for (const auto& [type, field, word] : fields(table, offset)) {
    if (type == 3 || type == 4) {
      auto text = [&] { return utf8(text16(table, word, type == 4)); };
      if (field == Key("name")) song.key = text();
      if (field == Key("title")) song.title = text();
      if (field == Key("artist")) song.artist = text();
      if (field == Key("year")) {
        const auto label = text();
        const size_t pos = label.find_first_of("0123456789");
        if (pos != std::string::npos && pos + 4 <= label.size() &&
            label.find_first_not_of("0123456789", pos) >= pos + 4)
          song.year = label.substr(pos, 4);
      }
    } else if (type == 2 || type == 1) {
      const float value = type == 2 ? std::bit_cast<float>(word) : float(int32_t(word));
      if (!std::isfinite(value)) continue;
      if (field == Key("hammer_on_measure_scale") && value > 0) song.hopo_scale = value;
      if (field == Key("band_playback_volume")) song.backing_db = std::clamp(value, -60.f, 12.f);
      if (field == Key("guitar_playback_volume")) song.guitar_db = std::clamp(value, -60.f, 12.f);
    } else if (type == 0xd) {
      if (field == Key("singer")) song.female = word == Key("female");
      if (!field && word == Key("use_coop_notetracks")) song.coop = true;
    }
  }
  for (char& c : song.key) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return song;
}

void samples(Gh3Song& song, const SourceFiles& files) {
  const std::string base = "data/music/" + song.key;
  song.bank = base + ".fsb.xen";
  check(files.Exists(song.bank), "Missing guitar audio bank");
  const auto table = read(files, base + ".dat.xen", 4096);
  const uint32_t n = BE32(table, 0);
  song.bank_bytes = BE32(table, 4);
  check(n > 0 && n <= 64 && table.size() == 8 + 20 * n && song.bank_bytes,
        "Invalid guitar audio directory");
  std::map<uint32_t, int> slots;
  uint64_t seen = 0;
  for (size_t p = 8; p < table.size(); p += 20) {
    const auto index = BE32(table, p + 4);
    check(index < n && !(seen & (1ull << index)) && slots.emplace(BE32(table, p), int(index)).second,
          "Invalid guitar audio sample index");
    seen |= 1ull << index;
  }
  auto slot = [&](const char* suffix) {
    const auto it = slots.find(Key(song.key + suffix));
    return it == slots.end() ? -1 : it->second;
  };
  // Two GH III songs have distinct solo and co-op charts, each with a
  // separate set of stems. Only the co-op set contains both playable parts.
  song.guitar = slot(song.coop ? "_coop_guitar" : "_guitar");
  song.rhythm = slot(song.coop ? "_coop_rhythm" : "_rhythm");
  song.backing = slot(song.coop ? "_coop_song" : "_song");
  song.preview = slot("_preview");
  check(song.guitar >= 0 && song.backing >= 0 && song.rhythm >= 0, "Missing guitar audio part");
}

// Array entries are inline for a singleton and indirect otherwise. Empty
// GH III sections use an untyped array instead of an empty integer array.
std::vector<uint32_t> array(Span file, size_t p, uint32_t element, uint32_t limit) {
  check(p + 12 <= file.size(), "Missing chart data");
  const uint32_t type = BE32(file, p), count = BE32(file, p + 4);
  if (type == 0x10000 && !count) return {};
  check(type == (0x10000 | (element << 8)) && count <= limit, "Invalid chart array");
  const size_t start = count == 1 ? p + 8 : BE32(file, p + 8);
  check(start + size_t(count) * 4 <= file.size(), "Truncated chart array");
  std::vector<uint32_t> out;
  out.reserve(count);
  for (size_t i = 0; i < count; ++i) out.push_back(BE32(file, start + i * 4));
  return out;
}

struct Chart {
  Span file;
  const std::string& key;
  std::unordered_map<uint32_t, uint32_t> sections;

  std::vector<uint32_t> get(const std::string& suffix, uint32_t type, uint32_t limit) const {
    const auto it = sections.find(Key(key + suffix));
    if (it == sections.end()) return {};
    return array(file, it->second, type, limit);
  }

  // Times and sustain lengths stay in the disc's millisecond clock. Only
  // HOPO decisions need positions in quarter notes across tempo changes.
  std::vector<uint32_t> bars;
  std::vector<double> quarters;
  void timing(launcher::CustomSong& out) {
    bars = get("_fretbars", 1, 100000);
    check(bars.size() > 8 && !bars.front() && bars.back() <= 3'600'000,
          "Missing or invalid guitar beat grid");
    CustomSection beats{"gh5_fretbar_note", 4, {}}, meter{"gh5_timesig_note", 6, {}};
    for (const uint32_t t : bars) AppendBE32(beats.data, t);
    auto rows = get("_timesig", 0xc, 4096);
    check(!rows.empty(), "Missing time signatures");
    for (uint32_t p : rows) {
      const auto row = array(file, p, 1, 3);
      check(row.size() == 3 && row[0] <= bars.back() && row[1] > 0 && row[1] <= 64 &&
            std::has_single_bit(row[2]) && row[2] <= 64, "Invalid time signature");
      AppendBE32(meter.data, row[0]);
      meter.data.push_back(uint8_t(row[1]));
      meter.data.push_back(uint8_t(row[2]));
    }
    quarters.push_back(0.0);
    uint8_t denominator = 4;
    size_t next = 0;
    for (size_t i = 0; i + 1 < bars.size(); ++i) {
      check(bars[i + 1] > bars[i], "Non-increasing guitar beat grid");
      while (next < meter.data.size() && BE32(meter.data, next) <= bars[i]) {
        denominator = meter.data[next + 5];
        next += 6;
      }
      quarters.push_back(quarters.back() + 4.0 / denominator);
    }
    out.sections["fretbar"] = std::move(beats);
    out.sections["timesig"] = std::move(meter);
  }

  void instrument(launcher::CustomSong& out, const Gh3Song& song, bool bass,
                  const std::string& difficulty) const {
    std::string part = bass ? "rhythm_" : "";
    if (song.coop) part = bass ? "rhythmcoop_" : "guitarcoop_";
    const auto raw = get("_song_" + part + difficulty, 1, 3 * 65536);
    check(!raw.empty() && raw.size() % 3 == 0, "Missing GH III-era guitar or rhythm chart");
    CustomSection notes{"gh5_instrument_note", 8, {}}, star{"gh5_star_note", 6, {}};
    // The source uses a tempo-relative HOPO distance with bit 5 as the
    // toggle. WoR instead stores the resulting flag in bit 6. See SightRead
    // https://github.com/GenericMadScientist/SightRead/blob/6cccf5670daebf2cf98fbb523cd8ac37e5791673/src/sightread/detail/qbmidiconverter.cpp#L3125-L3299
    double previous = 0;
    for (size_t i = 0; i < raw.size(); i += 3) {
      const auto time = raw[i], value = raw[i + 2], frets = value & 31;
      check(frets && value < 64 && time < bars.back() && (!i || time > raw[i - 3]),
            "Invalid guitar note event");
      size_t j = std::upper_bound(bars.begin(), bars.end(), time) - bars.begin() - 1;
      const double span = bars[j + 1] - bars[j], step = quarters[j + 1] - quarters[j];
      const double beat = quarters[j] + (time - bars[j]) * step / span;
      bool hopo = i && std::has_single_bit(frets) && (raw[i - 1] & 31) != frets &&
                  (beat - previous) * song.hopo_scale < 1.0;
      if (value & 32) hopo = !hopo;
      previous = beat;

      uint32_t length = raw[i + 1];
      if (length <= bars[1] / 2) length = uint32_t(span / (4.0 * step) + 0.5);
      if (i + 3 < raw.size()) {
        check(time < raw[i + 3], "Unordered guitar chart");
        length = std::min(length, raw[i + 3] - time - 1);
      }
      length = std::clamp(length, 1u, 65535u);
      AppendBE32(notes.data, time);
      AppendBE32(notes.data, (length << 16) | ((frets | (hopo ? 64 : 0)) << 8) | 31);
    }
    for (uint32_t p : get("_" + part + difficulty + "_star", 0xc, 8192)) {
      const auto row = array(file, p, 1, 3);
      check(row.size() == 3 && row[0] <= bars.back() && row[1] <= 65535, "Invalid star power phrase");
      AppendBE32(star.data, row[0]);
      star.data.push_back(uint8_t(row[1] >> 8));
      star.data.push_back(uint8_t(row[1]));
    }
    const auto prefix = (bass ? "bass" : "guitar") + difficulty;
    out.sections[prefix + "instrument"] = std::move(notes);
    out.sections[prefix + "starpower"] = std::move(star);
    launcher::CapNotes(out.sections, prefix);
  }

  // The background cues place the hands and animate the drum kit. They
  // never count as a playable drum chart. See the GH III cue conventions
  // documented at https://github.com/mtolly/onyx/blob/033b4be7a26c967de28119cc5ebfb0733d4e112d/haskell/packages/onyx-lib/src/Onyx/Neversoft/GH3/MidQB.hs#L461-L485
  void stage(launcher::ShowSong& show) const {
    using Piece = launcher::DrumPiece;
    static constexpr Piece kit[] = {Piece::kKick, Piece::kFloorTom, Piece::kTom2, Piece::kTom1,
        Piece::kSnare, Piece::kHat, Piece::kHat, Piece::kRide, Piece::kCrash, Piece::kCrash};
    static constexpr unsigned wor[] = {0, 2, 3, 4, 5, 9, 9, 12, 14, 15};
    for (uint32_t offset : get("_drums_notes", 0xc, 65536)) {
      const auto cue = array(file, offset, 1, 4);
      if (cue.size() < 2 || cue[0] >= bars.back()) continue;
      const auto pitch = cue[1];
      const bool right = pitch >= 48;
      if (pitch < 36 || pitch > 57 || (pitch - 36) % 12 >= std::size(kit)) continue;
      const auto piece = (pitch - 36) % 12;
      show.drums.emplace_back(cue[0], pitch == 36 ? Piece::kKickLeft : kit[piece]);
      show.direction.strokes.emplace_back(cue[0], wor[piece] + (right ? 30 : 0));
    }
    for (uint32_t offset : get("_anim_notes", 0xc, 65536)) {
      const auto cue = array(file, offset, 1, 4);
      if (cue.size() < 2 || cue[0] >= bars.back()) continue;
      const auto pitch = cue[1];
      if (pitch >= 118 && pitch <= 127) show.direction.hands[0].emplace_back(cue[0], 128 - pitch);
      if (pitch >= 101 && pitch <= 110) show.direction.hands[1].emplace_back(cue[0], 111 - pitch);
    }
  }
};
}  // namespace

std::vector<Gh3Song> gh3_list(const SourceFiles& files, bool aerosmith) {
  const auto index = unpack(files, "data/compressed/pak/qb.pak.xen");
  const auto pab = unpack(files, "data/compressed/pak/qb.pab.xen");
  const auto catalog = launcher::ghqb::ReadSplitPak(index, pab);
  std::vector<Gh3Song> songs;
  for (const auto& entry : catalog) {
    if (entry.full != Key("scripts\\guitar\\songlist.qb")) continue;
    for (const auto& item : QbItems(entry.data, entry.full)) {
      if (item.type != 0xa || item.key != Key("permanent_songlist_props")) continue;
      for (const auto& row : fields(entry.data, item.word, 512)) {
        if (row.type != 0xa) continue;
        auto song = properties(entry.data, row.word);
        // Exclude the credits alias of a regular song, sync tests and lessons.
        if (song.key.empty() || row.name != Key(song.key) || song.key.starts_with("tutorial") ||
            song.key.starts_with("synctest") || song.key == "credits") continue;
        check(song.key.size() <= 96 &&
              song.key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_-") == std::string::npos,
              "Unsupported song identifier");
        if (aerosmith) {
          // Both rows have chart and bank files on the retail disc. One is
          // an internal test without a playable set of difficulties. The
          // other repeats Kings and Queens for the end credits. Keep the
          // two distinct Joe Perry arrangements, which are both playable.
          if (song.key == "timrapptest" || song.key == "kingsandqueenscredits") continue;
          // Its catalog also references GH III songs absent from this disc.
          if (!files.Exists(chartPath(song.key))) continue;
        }
        check(!song.title.empty() && files.Exists(chartPath(song.key)), "Missing song title or chart");
        samples(song, files);
        const uint32_t labels = Key("songs\\" + song.key + ".mid_text.qb");
        for (const auto& text : catalog) {
          if (text.full != labels) continue;
          for (const auto& field : QbItems(text.data, text.full)) {
            if (field.type == 4 || field.type == 3)
              song.marker_names.emplace(field.key, text16(text.data, field.word, field.type == 4));
          }
        }
        songs.push_back(std::move(song));
      }
    }
  }
  check(!songs.empty(), aerosmith ? "No compatible Aerosmith disc tracklist"
                                  : "No compatible Guitar Hero III disc tracklist");
  return songs;
}

launcher::CustomSong gh3_chart(const SourceFiles& files, const Gh3Song& song, const std::string& id) {
  const auto pak = unpack(files, chartPath(song.key));
  const auto fileKey = Key("songs\\" + song.key + ".mid.qb");
  Chart chart{{}, song.key, {}, {}, {}};
  for (const auto& entry : PakEntries(pak)) {
    if (entry.full == fileKey) chart.file = Span(pak).subspan(entry.at, entry.size);
  }
  check(!chart.file.empty() && BE32(chart.file, 4) == chart.file.size(), "Missing or incomplete guitar chart");
  for (const auto& item : QbItems(chart.file, fileKey))
    if (item.type == 0xc) chart.sections.emplace(item.key, item.word);

  launcher::CustomSong out;
  out.id = id;
  chart.timing(out);
  for (bool bass : {false, true})
    for (const char* difficulty : {"easy", "medium", "hard", "expert"})
      chart.instrument(out, song, bass, difficulty);

  launcher::ShowSong show;
  show.id = id;
  show.beats = chart.bars;
  chart.stage(show);
  for (bool bass : {false, true}) {
    const auto& notes = out.sections.at(bass ? "bassexpertinstrument" : "guitarexpertinstrument").data;
    auto& part = bass ? show.bass : show.guitar;
    for (size_t p = 0; p < notes.size(); p += 8)
      part.push_back({double(BE32(notes, p)), uint32_t(notes[p + 6] & 31)});
  }

  CustomSection markers{"gh5_marker_note", 8, {}};
  for (uint32_t p : chart.get("_markers", 0xa, 4096)) {
    uint32_t time = UINT32_MAX;
    std::u16string name;
    for (const auto& f : fields(chart.file, p)) {
      if (f.name == Key("time") && f.type == 1) time = f.word;
      if (f.name != Key("marker")) continue;
      if (f.type == 3 || f.type == 4) name = text16(chart.file, f.word, f.type == 4);
      else if (auto i = song.marker_names.find(f.word); i != song.marker_names.end()) name = i->second;
    }
    if (name.empty() || time >= chart.bars.back()) continue;
    AppendBE32(markers.data, time);
    AppendBE32(markers.data, launcher::CustomMarkerKey(name));
    show.sections.emplace_back(time, utf8(name));
    out.section_names.push_back(std::move(name));
  }
  out.sections["guitarmarkers"] = std::move(markers);
  out.show = launcher::MakeStageShow(show);
  return out;
}

}  // namespace gh::legacy

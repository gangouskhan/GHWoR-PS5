// Convert a disc's original Guitar Hero II MIDI to the same WoR sections used
// by GXNova's custom song importer. No external tools are required at runtime.
// Includes code from GXNova Launcher, Copyright (c) 2026 Gustavo Garcia and the GXNova Launcher contributors: https://github.com/ElGuslml/GXNovaLauncher
#include "gh/gh2_midi.h"

#include "gh_formats.h"
#include "song_import.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string_view>
#include <utility>
#include <vector>

namespace gh::legacy {
namespace {

using launcher::CustomSection;
using Bytes = std::span<const uint8_t>;
#include "gx_gh2_midi.inc"

void check(bool valid, const char* reason) {
  if (!valid) throw std::runtime_error(std::string("GH II MIDI: ") + reason);
}

struct Cursor {
  Bytes data;

  Bytes take(size_t size) {
    check(size <= data.size(), "truncated file");
    const auto result = data.first(size);
    data = data.subspan(size);
    return result;
  }

  uint8_t byte() { return take(1)[0]; }

  uint32_t length() {
    uint32_t n = 0;
    for (int i = 0; i < 4; ++i) {
      const auto b = byte();
      n = (n << 7) | (b & 127);
      if (!(b & 128)) return n;
    }
    throw std::runtime_error("GH II MIDI: invalid variable-length value");
  }

  Bytes chunk(uint32_t type) {
    const auto header = take(8);
    check(BE32(header, 0) == type, "unexpected chunk");
    return take(BE32(header, 4));
  }
};

struct MidiTrack {
  struct Span {
    int64_t tick, length;
    uint8_t key;
  };
  std::vector<Span> spans;  // In note-on order, even across overlapping sustains.
  std::vector<std::pair<int64_t, std::string_view>> texts;
};

struct Midi {
  int resolution = 0;
  int64_t end = 0;
  size_t events = 0;
  std::vector<Tempo> tempos;
  std::vector<Signature> signatures;
  std::map<std::string_view, MidiTrack> tracks;

  const MidiTrack* find(std::string_view name) const {
    auto it = tracks.find(name);
    return it == tracks.end() ? nullptr : &it->second;
  }

  void read_track(Cursor in, bool conductor) {
    MidiTrack track;
    std::string_view name;
    std::array<uint32_t, 16 * 128> active{};  // One-based span index per channel and key.
    int64_t tick = 0;
    uint8_t status = 0;
    for (;;) {
      check(++events <= 500000, "too many events");
      tick += in.length();
      const uint8_t first = in.byte();
      if (first == 0xFF) {
        const auto type = in.byte();
        const auto data = in.take(in.length());
        if (type == 0x2F) {
          check(data.empty(), "invalid track ending");
          end = std::max(end, tick);
          if (!name.empty()) tracks.emplace(name, std::move(track));
          return;
        }
        if (type == 3 || type == 1 || type == 6) {
          std::string_view text(reinterpret_cast<const char*>(data.data()), data.size());
          while (text.ends_with('\0')) text.remove_suffix(1);
          if (type == 3) name = text;
          else track.texts.emplace_back(tick, text);
        } else if (conductor && type == 0x51) {
          check(data.size() == 3, "invalid tempo event");
          const unsigned us = (data[0] << 16) | (data[1] << 8) | data[2];
          check(us >= 1000, "invalid tempo");
          tempos.push_back({tick, double(us), 1000.0});
        } else if (conductor && type == 0x58) {
          check(data.size() == 4 && data[0] && data[1] < 8, "invalid time signature");
          signatures.push_back({tick, data[0], 1 << data[1]});
        }
        continue;
      }
      if (first == 0xF0 || first == 0xF7) {
        in.take(in.length());
        continue;
      }
      if (first & 128) status = first;
      check(status >= 0x80 && status < 0xF0, "invalid running status");
      const uint8_t type = status & 0xF0;
      const uint8_t key = first & 128 ? in.byte() : first;
      const uint8_t velocity = type == 0xC0 || type == 0xD0 ? 0 : in.byte();
      check(key < 128 && velocity < 128, "invalid channel event");
      auto& pending = active[128 * (status & 15) + key];
      if (type == 0x90 && velocity) {
        track.spans.push_back({tick, -1, key});
        pending = uint32_t(track.spans.size());
      } else if ((type == 0x80 || type == 0x90) && pending) {
        auto& span = track.spans[pending - 1];
        span.length = tick - span.tick;
        pending = 0;
      }
    }
  }

  explicit Midi(Bytes bytes) {
    check(bytes.size() <= 8 * 1024 * 1024, "oversize chart");
    Cursor in{bytes};
    const auto header = in.chunk(0x4D546864);  // MThd
    check(header.size() >= 6 && BE16(header, 0) == 1, "expected a format 1 chart");
    const int count = BE16(header, 2);
    resolution = BE16(header, 4);
    check(resolution && resolution < 0x8000 && count && count <= 64, "invalid MIDI header");
    for (int i = 0; i < count; ++i) read_track({in.chunk(0x4D54726B)}, i == 0);  // MTrk
    if (signatures.empty() || signatures.front().tick) signatures.insert(signatures.begin(), {0, 4, 4});
  }
};

void performance(const MidiTrack& track, const TempoMap& map, launcher::ShowSong& show, size_t who) {
  using State = launcher::Direction::State;
  for (const auto& [tick, text] : track.texts) {
    State state;
    if (text == "[idle]") state = State::kIdle;
    else if (text == "[solo_on]") state = State::kSolo;
    else if (text == "[wail_on]") state = State::kIntense;
    else if (text == "[play]" || text == "[solo_off]" || text == "[wail_off]") state = State::kPlay;
    else continue;
    show.direction.states[who].emplace_back(map.Ms(tick), state);
  }
}

// GH II's five lanes and star power span are relative to each difficulty's
// green. Keys 40-59 animate the hand. Face-off markers never become notes.
// https://thenathannator.github.io/GuitarGame_ChartFormats/Implementation-Specific/Guitar-Hero-1-and-2/MIDI-Tracks/Guitar/
void instrument(const MidiTrack& track, const TempoMap& map, bool bass, unsigned hopo_ticks,
                launcher::CustomSong& out, launcher::ShowSong& show, int64_t& last_tick) {
  constexpr std::array levels = {"easy", "medium", "hard", "expert"};
  std::array<Track, 4> parts;
  const int64_t res = map.resolution();
  performance(track, map, show, bass);
  for (const auto& [tick, length, key] : track.spans) {
    if (key >= 40 && key <= 59) show.direction.hands[bass].emplace_back(map.Ms(tick), key - 39);
    if (key < 60 || key > 103) continue;
    auto& part = parts[(key - 60) / 12];
    const unsigned lane = (key - 60) % 12;
    if (lane == 7) {
      check(length >= 0 && part.star.size() < launcher::kMaxTrackNotes, "invalid star power span");
      part.star.emplace_back(tick, length);
    } else if (lane < 5) {
      check(length >= 0, "unterminated note");
      auto& notes = part.notes;
      if (notes.empty() || (tick - notes.back().tick) * 480 > 10 * res) {
        check(notes.size() < launcher::kMaxTrackNotes, "instrument exceeds the WoR note limit");
        notes.push_back({tick});
      }
      auto& chord = notes.back();
      chord.frets |= 1u << lane;
      if (length * 480 >= 160 * res) chord.length = std::max(chord.length, tick + length - chord.tick);
      last_tick = std::max(last_tick, chord.tick + chord.length);
    }
  }

  auto& gems = bass ? show.bass : show.guitar;
  for (size_t i = levels.size(); i-- > 0;) {
    auto& part = parts[i];
    if (part.notes.empty()) continue;
    const Note* previous = nullptr;
    const bool hardest = gems.empty();
    for (auto& n : part.notes) {
      n.hopo = previous && std::has_single_bit(n.frets) && !(previous->frets & n.frets)
          && (n.tick - previous->tick) * 480 <= hopo_ticks * res;
      previous = &n;
      if (hardest) gems.push_back({map.Ms(n.tick), n.frets});
    }
    const std::string base = std::string(bass ? "bass" : "guitar") + levels[i];
    out.sections[base + "instrument"] = Instrument(part.notes, map);
    out.sections[base + "starpower"] = StarPower(part.star, map);
  }
  check(!gems.empty(), "empty instrument track");
}

void timing(const Midi& midi, const TempoMap& map, int64_t last_tick,
            launcher::CustomSong& out, launcher::ShowSong& show) {
  const auto end = std::max(map.Ms(midi.end), map.Ms(last_tick) + 3000);
  Section bars{{"gh5_fretbar_note", 4, {}}};
  for (int64_t tick = 0; map.Ms(tick) <= end; tick += midi.resolution) {
    check(show.beats.size() < 65536, "too many beats");
    const auto time = uint32_t(Round(map.Ms(tick)));
    show.beats.push_back(time);
    bars.U32(time);
  }
  out.sections["fretbar"] = std::move(bars.s);

  Section signatures{{"gh5_timesig_note", 6, {}}};
  for (const auto& s : midi.signatures) {
    signatures.U32(uint32_t(Round(map.Ms(s.tick))));
    signatures.U8(s.beats);
    signatures.U8(s.unit);
  }
  out.sections["timesig"] = std::move(signatures.s);

  Section markers{{"gh5_marker_note", 8, {}}};
  if (const auto* events = midi.find("EVENTS")) {
    for (const auto& [tick, text] : events->texts) {
      if (!text.starts_with("[section ") || !text.ends_with(']') || text.size() <= 10) continue;
      check(text.size() <= 256 && show.sections.size() < 4096, "invalid section list");
      std::string name(text.substr(9, text.size() - 10));
      std::replace(name.begin(), name.end(), '_', ' ');
      auto& label = out.section_names.emplace_back();
      for (unsigned char c : name) label.push_back(c);
      markers.U32(uint32_t(Round(map.Ms(tick))));
      markers.U32(launcher::CustomMarkerKey(label));
      show.sections.emplace_back(map.Ms(tick), std::move(name));
    }
  }
  out.sections["guitarmarkers"] = std::move(markers.s);
}

}  // namespace

launcher::CustomSong gh2_chart(Bytes bytes, const std::string& id, bool coop, unsigned hopo_ticks) {
  Midi midi(bytes);
  const TempoMap map(midi.resolution, std::move(midi.tempos), 0);
  check(map.Ms(midi.end) <= 3600000, "chart exceeds one hour");
  launcher::CustomSong out;
  launcher::ShowSong show;
  show.id = out.id = id;
  int64_t last_tick = 0;
  auto* guitar = coop ? midi.find("PART GUITAR COOP") : nullptr;
  if (!guitar) guitar = midi.find("PART GUITAR");
  check(guitar, "missing lead guitar");
  instrument(*guitar, map, false, hopo_ticks, out, show, last_tick);
  auto* bass = midi.find("PART BASS");
  if (!bass) bass = midi.find("PART RHYTHM");
  if (bass) instrument(*bass, map, true, hopo_ticks, out, show, last_tick);
  if (auto* drums = midi.find("BAND DRUMS")) performance(*drums, map, show, 2);
  if (auto* singer = midi.find("BAND SINGER")) performance(*singer, map, show, 3);
  timing(midi, map, last_tick, out, show);
  out.show = launcher::MakeStageShow(show);
  return out;
}

launcher::CustomSong gh2_chart(Bytes bytes, const std::string& id) {
  return gh2_chart(bytes, id, false);
}

}  // namespace gh::legacy

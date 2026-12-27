// Synthetic button events only. No game data is required for the test.
#include "gh/gh2_midi.h"

#include "gh_formats.h"
#include "song_import.h"

#include <cassert>
#include <stdexcept>
#include <string_view>

namespace {
using Bytes = std::vector<uint8_t>;
using gh::BE16;
using gh::BE32;
using gh::legacy::gh2_chart;

struct Track {
  Bytes bytes;
  unsigned tick = 0;

  void vlq(unsigned n, bool more = false) {
    if (n >= 128) vlq(n >> 7, true);
    bytes.push_back(uint8_t((n & 127) | (more ? 128 : 0)));
  }

  void event(unsigned at, std::initializer_list<uint8_t> data) {
    assert(at >= tick);
    vlq(at - tick);
    bytes.insert(bytes.end(), data);
    tick = at;
  }

  void text(unsigned at, uint8_t type, std::string_view value) {
    assert(value.size() < 128);
    event(at, {0xFF, type, uint8_t(value.size())});
    bytes.insert(bytes.end(), value.begin(), value.end());
  }

  void add(Bytes& midi, unsigned end) {
    event(end, {0xFF, 0x2F, 0});
    gh::AppendBE32(midi, 0x4D54726B);
    gh::AppendBE32(midi, uint32_t(bytes.size()));
    midi.insert(midi.end(), bytes.begin(), bytes.end());
  }
};

Bytes fixture(bool rhythm) {
  Bytes midi{'M','T','h','d', 0,0,0,6, 0,1, 0,5, 1,224};
  Track tempo;
  tempo.event(0, {0xFF, 0x51, 3, 7, 0xA1, 0x20});  // 120 BPM
  tempo.event(0, {0xFF, 0x58, 4, 4, 2, 24, 8});
  tempo.event(480, {0xFF, 0x51, 3, 15, 0x42, 0x40});  // 60 BPM
  tempo.event(480, {0xFF, 0x58, 4, 3, 3, 24, 8});
  tempo.add(midi, 480);

  Track guitar;
  guitar.text(0, 3, "PART GUITAR");
  guitar.text(0, 1, "[play]");
  guitar.event(0, {0xC1, 12});
  guitar.event(0, {0xD1, 10});
  guitar.event(0, {0xF0, 2, 0, 0xF7});
  guitar.event(0, {0x90, 40, 127});  // Hand animation
  for (uint8_t key : {60, 72, 84, 96, 67, 79, 91, 103, 105, 106}) guitar.event(0, {key, 127});
  guitar.event(10, {97, 127});  // Snap to the first note.
  for (uint8_t key : {40, 60, 72, 84, 96, 97, 105, 106}) guitar.event(30, {key, 0});
  guitar.event(120, {67, 0});
  guitar.event(170, {99, 127});  // Exactly at the HOPO threshold
  guitar.event(240, {79, 0});
  guitar.event(329, {99, 0});  // Just below the sustain cutoff
  guitar.event(339, {99, 127});  // Repeated fret
  guitar.event(360, {91, 0});
  guitar.event(499, {99, 0});  // Sustained across the tempo change
  guitar.event(510, {98, 127});  // Outside the HOPO threshold
  guitar.event(540, {0x80, 98, 32});
  guitar.event(680, {0x90, 100, 127});
  guitar.event(681, {96, 127});
  for (uint8_t key : {96, 100, 103}) guitar.event(720, {key, 0});
  guitar.add(midi, 720);

  for (bool lead : {false, true}) {
    Track part;
    part.text(0, 3, lead ? "PART GUITAR COOP" : rhythm ? "PART RHYTHM" : "PART BASS");
    for (uint8_t green : {60, 72, 84, 96}) {
      part.event(0, {0x91, uint8_t(green + 2), 127});
      part.event(0, {uint8_t(green + 7), 127});
    }
    for (uint8_t green : {60, 72, 84, 96}) {
      part.event(240, {0x81, uint8_t(green + 2), 0});
      part.event(240, {uint8_t(green + 7), 0});
    }
    part.add(midi, 240);
  }
  Track events;
  events.text(0, 3, "EVENTS");
  events.text(960, 1, "[section Test_A]");
  events.text(5760, 1, "[end]");
  events.add(midi, 5760);
  return midi;
}

void check_chart() {
  const auto bytes = fixture(false);
  const auto song = gh2_chart(bytes, "test");
  assert(song.id == "test");
  const auto& bars = song.sections.at("fretbar").data;
  assert(bars.size() == 13 * 4 && BE32(bars, 0) == 0 && BE32(bars, 4) == 500);
  assert(BE32(bars, 8) == 1500 && BE32(bars, 48) == 11500);
  const auto& signatures = song.sections.at("timesig").data;
  assert(signatures.size() == 12 && signatures[4] == 4 && signatures[5] == 4);
  assert(BE32(signatures, 6) == 500 && signatures[10] == 3 && signatures[11] == 8);
  const auto& markers = song.sections.at("guitarmarkers").data;
  assert(song.section_names.size() == 1 && song.section_names.front() == u"Test A");
  assert(markers.size() == 8 && BE32(markers, 0) == 1500);
  assert(BE32(markers, 4) == launcher::CustomMarkerKey(u"Test A"));
  const auto& lead = song.sections.at("guitarexpertinstrument").data;
  assert(lead.size() == 5 * 8 && lead[6] == 3 && lead[14] == (8 | 64));
  assert(lead[22] == 8 && lead[30] == 4 && lead[38] == 17);
  assert(BE16(lead, 12) == 125 && BE16(lead, 20) == 186);
  unsigned expected = 0;
  for (std::string diff : {"easy", "medium", "hard", "expert"}) {
    const auto& star = song.sections.at("guitar" + diff + "starpower").data;
    expected += 125;
    assert(star.size() == 6 && BE16(star, 4) == (diff == "expert" ? 1000 : expected));
    assert(song.sections.at("guitar" + diff + "instrument").data.size() == (diff == "expert" ? 40 : 8));
    assert(song.sections.at("bass" + diff + "instrument").data.size() == 8);
    assert(BE16(song.sections.at("bass" + diff + "starpower").data, 4) == 250);
  }
  assert(!song.show.cuts.empty() && !launcher::CustomSongPak(song).empty());
  const auto narrow = gh2_chart(bytes, "test", false, 169);
  assert(narrow.sections.at("guitarexpertinstrument").data[14] == 8);
  const auto coop = gh2_chart(fixture(true), "test", true);
  const auto& other = coop.sections.at("guitarexpertinstrument").data;
  assert(other.size() == 8 && other[6] == 4);
  assert(coop.sections.at("bassexpertinstrument").data == song.sections.at("bassexpertinstrument").data);
}

void rejects(const Bytes& midi) {
  try {
    gh2_chart(midi, "invalid");
    assert(false);
  } catch (const std::runtime_error&) {
  }
}
}  // namespace

int main() {
  check_chart();
  rejects({});
  auto broken = fixture(false);
  broken.pop_back();
  rejects(broken);
  broken = fixture(false);
  broken[12] = 0x80;  // SMPTE
  rejects(broken);
  broken = fixture(false);
  for (int i = 22; i < 26; ++i) broken[i] = 0x80;  // Overlong delta time
  rejects(broken);
}

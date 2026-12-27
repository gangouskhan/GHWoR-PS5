#include "gh/diagnostic.h"
#include "gh/video.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

namespace {
using gh::Diagnostic;
using gh::Video;

#define CHECK(test) do { if (!(test)) { \
  fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); abort(); \
} } while (false)

void test_controls() {
  Diagnostic d;
  gh::GuitarState chord{};
  chord.frets = 0x1a;
  chord.up = true;
  d.sample(10, 0x0e6f, 0x0249, chord);
  d.sample(10, 0x0e6f, 0x0249, chord);
  d.sample(10, 0x0e6f, 0x0249, {});
  d.sample(10, 0x0e6f, 0x0249, chord);
  CHECK(!d.tick(10, true, false, "USB"));
  CHECK(d.up == 2 && d.down == 0 && d.reports == 4);
  CHECK(d.name && d.state.frets == 0x1a);
  CHECK(!d.tick(100, false, false, "Unplugged"));
  CHECK(!d.name && !d.state.up && d.state.frets == 0 && d.up_until == 0);
  CHECK(!d.tick(120009, false, false, "Waiting"));
  CHECK(d.tick(120010, false, false, "Waiting"));

  d = {};
  chord.start = true;
  d.sample(0, 0x0e6f, 0x0249, chord);
  CHECK(!d.tick(0, true, false, ""));
  CHECK(!d.tick(2000, true, false, ""));  // No fresh guitar packet.
  for (unsigned t = 3000; t <= 5000; t += 100) {
    d.sample(t, 0x0e6f, 0x0249, chord);
    CHECK(d.tick(t, true, false, "") == (t == 5000));
  }
  d = {};
  CHECK(!d.tick(10, false, true, ""));
  CHECK(!d.tick(1010, false, false, ""));
  CHECK(!d.tick(2010, false, true, ""));
  CHECK(!d.tick(4009, false, true, ""));
  CHECK(d.tick(4010, false, true, ""));
}

void write_ppm(const char* path, const std::vector<uint32_t>& frame) {
  FILE* file = fopen(path, "wb");
  CHECK(file);
  fprintf(file, "P6\n%d %d\n255\n", Video::width, Video::height);
  for (int y = 0; y < Video::height; ++y) {
    uint8_t row[3 * Video::width];
    for (int x = 0; x < Video::width; ++x) {
      const auto color = frame[size_t(y * Video::width + x)];
      for (int j = 0; j < 3; ++j) row[3 * x + j] = uint8_t(color >> (16 - 8 * j));
    }
    CHECK(fwrite(row, 1, sizeof(row), file) == sizeof(row));
  }
  CHECK(fclose(file) == 0);
}
}  // namespace

int main(int argc, char** argv) {
  test_controls();
  std::vector<uint32_t> panel(Video::width * Video::height);
  std::vector<uint32_t> frame(panel.size());
  Diagnostic::draw_panel(panel.data());
  Diagnostic d;
  const char* mode = argc >= 3 ? argv[2] : "live";
  if (strcmp(mode, "live") == 0) {
    gh::GuitarState demo{};
    demo.frets = 0x05;
    demo.solo_frets = 0x08;
    demo.whammy = 154;
    demo.tilt = 49;
    demo.p1 = true;
    demo.up = true;
    d.sample(5000, 0x0e6f, 0x0249, demo);
    d.reports = 20547;
    d.up = 42;
    d.down = 37;
    d.tick(5000, true, false, "USB 0e6f:0249 receiving");
  } else if (strcmp(mode, "xplorer") == 0) {
    uint8_t report[20]{0, 20, 0, 0, 66, 142, 0, 0, 0, 0, 0, 128, 0xc6, 0xfa};
    gh::GuitarState state;
    for (int step = 0; step < 27; ++step) {
      report[2] = step % 2 ? (step % 4 == 1 ? 1 : 2) : 0;
      report[3] = 0xb0;
      CHECK(gh::decode_guitar(0x1430, 0x4748, report, sizeof(report), state));
      d.sample(step * 40, 0x1430, 0x4748, state);
    }
    CHECK(d.name && d.up == 7 && d.down == 6 && d.state.frets == 7);
    CHECK(!d.tick(1040, true, false, "USB 1430:4748 receiving"));
  } else if (strcmp(mode, "denied") == 0) {
    d.access_denied = true;
    CHECK(!d.tick(2000, false, false, "Xplorer input unavailable (13) - see boot.log"));
  } else if (strcmp(mode, "waiting") == 0) {
    d.tick(16400, false, false, "No supported USB guitar");
  } else if (strcmp(mode, "error") == 0) {
    d.tick(200, false, true, "");
    d.tick(1677, false, true, "USB 0e6f:0249 unexpected report f2 (51 bytes)");
  } else {
    fprintf(stderr, "usage: %s [output.ppm [live|xplorer|denied|waiting|error]]\n", argv[0]);
    return 2;
  }
  d.draw(frame.data(), panel.data());
  CHECK(frame[0] != 0 && frame.back() != 0 && frame != panel);
  if (argc >= 2) write_ppm(argv[1], frame);
  puts("Diagnostic controls and render checks passed");
}

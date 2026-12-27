// This test drives the production wrapper against a memory-only Video.
#include "gh/install_screen.h"
#include "gh/registration.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace {
using gh::Video;
constexpr int width = Video::width, height = Video::height;
uint32_t pixels[height * width];
int opens, closes, presents;
bool fail_open, fail_present;

#define CHECK(test) do { if (!(test)) { \
  fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #test); abort(); \
} } while (false)

int count_color(uint32_t rgb, int y0, int y1) {
  int result = 0;
  for (int y = y0; y < y1; ++y)
    for (int x = 732; x < 1824; ++x)
      if (pixels[y * width + x] == (0xff000000 | rgb)) ++result;
  return result;
}

void save_preview(const char* path) {
  FILE* file = fopen(path, "wb");
  CHECK(file);
  fprintf(file, "P6\n%d %d\n255\n", width, height);
  for (int y = 0; y < height; ++y) {
    uint8_t row[width * 3];
    for (int x = 0; x < width; ++x) {
      const auto color = pixels[y * width + x];
      for (int j = 0; j < 3; ++j) row[3 * x + j] = uint8_t(color >> (16 - 8 * j));
    }
    CHECK(fwrite(row, 1, sizeof(row), file) == sizeof(row));
  }
  CHECK(fclose(file) == 0);
}
}  // namespace

namespace gh {
int Video::open() noexcept {
  if (fail_open) return -1;
  ++opens;
  canvas_ = ::pixels;
  return 0;
}

int Video::present() noexcept {
  CHECK(canvas_ == ::pixels);
  ++presents;
  return fail_present ? -1 : 0;
}

void Video::close() noexcept {
  if (canvas_) ++closes;
  canvas_ = nullptr;
}
}  // namespace gh

int main(int argc, char** argv) {
  {
    gh::InstallScreen screen;
    fail_open = true;
    CHECK(!screen.open());
    screen.show("No display", nullptr, 0, nullptr);
    CHECK(presents == 0);
    fail_open = false;
    CHECK(screen.open());
    screen.show("Checking disc", "Synthetic.iso", 0, nullptr);
    CHECK(count_color(0x353b44, 250, 830) == 100 * 6 * 41);
    screen.show("Installing game", "Warriors of Rock", 64,
                "Keep the console on until installation finishes.");
    CHECK(count_color(0x353b44, 250, 830) == 36 * 6 * 41);
    CHECK(count_color(0xfff3da, 880, 1030) > 0);
    if (argc >= 2) save_preview(argv[1]);

    screen.show("Warriors of Rock required",
                "Put the Xbox 360 Warriors of Rock ISO in /data/ghwor/isos/ and press Cross.",
                -1, "Press Cross to retry Disc Setup or Triangle for Fret Test. Close the game from the PS5 menu.");
    CHECK(count_color(0x353b44, 250, 830) == 0);
    CHECK(count_color(0xffb748, 250, 830) == 0);
    if (argc >= 3) save_preview(argv[2]);

    char long_string[4096];
    memset(long_string, 'A', sizeof(long_string) - 1);
    long_string[sizeof(long_string) - 1] = 0;
    screen.show(long_string, long_string, 1234, long_string);
    CHECK(count_color(0x7bfada, 250, 830) >= 100 * 6 * 36);
    screen.show("Title\nwrap\n3", "a b c\nfile_name.iso\nend\n...", 100, "");
    CHECK(count_color(0xfff3da, 880, 1030) == 0);
    screen.show(nullptr, nullptr, -1, nullptr);
    CHECK(count_color(0xfff3da, 250, 830) == 0);
    CHECK(presents == 6);
    for (unsigned i = 0; i < gh::render::count; ++i) {
      screen.graphics(gh::render::Mode(i), gh::render::Mode::rhythm);
      for (unsigned j = 0; j < gh::render::count; ++j) {
        auto amber = count_color(0xffb748, 392 + 78*j, 460 + 78*j);
        CHECK((amber > 0) == (j == i));
      }
      if (i == 0 && argc >= 4) save_preview(argv[3]);
    }
    screen.show("Done", nullptr, -1, nullptr);
    CHECK(count_color(0xffb748, 250, 830) == 0);
    screen.close();
    screen.close();
    CHECK(closes == 1);

    CHECK(screen.open());
    fail_present = true;
    screen.show("Error", nullptr, -1, nullptr);
    screen.show("Closed", nullptr, -1, nullptr);
    CHECK(presents == 8 + int(gh::render::count) && closes == 2);
    fail_present = false;
    CHECK(screen.open());
    gh::guitar::PanelState state{
      "RIFFMASTER PS5  /  USB FS", "Green + red + strum down",
      "Hold green and red together. Strum down, then release.",
      "Check 8 of 10    /    Required", "Hold Options for 2 seconds to cancel", 7, 3, 0, 0, 16};
    screen.instrument(state);
    CHECK(count_color(0x7bfada, 660, 673) == 7*100*13);
    if (argc >= 5) save_preview(argv[4]);
    screen.instrument({"Guitar registration  /  PS5 buttons", "Review controls",
      "Frets and strum verified\nWhammy untested   Tilt untested\nStar button OK   Pause OK",
      "Button mode has no analog bar or tilt.\nTry P1 or touchpad for Star Power.",
      "Cross   Save and play     Triangle   Retry\nHold Options for 2 seconds to cancel",
      10, 0, -1, 0, 0});
    CHECK(count_color(0x7bfada, 660, 673) == 10*100*13);
    if (argc >= 6) save_preview(argv[5]);
    screen.instrument({long_string, long_string, long_string, long_string, long_string,
                       99, 255, 100, -1, 123456});
  }
  CHECK(opens == 3 && closes == opens);
  puts("Installer display tests passed");
}

#include "gh/install_screen.h"
#include "gh/registration.h"
#include "gh/panel_font.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

namespace gh {
namespace {
using Color = uint32_t;
constexpr Color cream = 0xfff3da, amber = 0xffb748, mint = 0x7bfada;
constexpr int left = 96, right = 1824, column = 732, middle = 524;

Color mix(Color a, Color b, unsigned n) {
  constexpr Color rb = 0xff00ff, g = 0x00ff00;
  return (((a & rb) * (256 - n) + (b & rb) * n) >> 8 & rb) |
         (((a & g) * (256 - n) + (b & g) * n) >> 8 & g);
}

// Wrap at a space if possible, breaking long filenames as needed. The last
// visible line ends in an ellipsis when it cannot hold the full message.
struct Lines {
  int count = 0;
  char text[3][96]{};

  Lines(const char* msg, int columns, int limit) {
    if (!msg) return;
    if (columns > 95) columns = 95;
    while (count < limit) {
      while (*msg == ' ' || *msg == '\n') ++msg;
      if (!*msg) break;
      int n = 0, space = 0;
      while (n < columns && msg[n] && msg[n] != '\n') {
        if (msg[n] == ' ') space = n;
        ++n;
      }
      if (space && msg[n] && msg[n] != ' ' && msg[n] != '\n' && count + 1 < limit) n = space;
      memcpy(text[count], msg, size_t(n));
      msg += n;
      while (*msg == ' ' || *msg == '\n') ++msg;
      if (*msg && count + 1 == limit) {
        const int start = n >= 3 ? n - 3 : 0;
        memcpy(&text[count][start], "...", 3);
      }
      ++count;
    }
  }
};

struct Panel {
  uint32_t* frame;

  // All message lengths are bounded in Lines before rasterization.
  void rect(int x, int y, int w, int h, Color rgb) const {
    for (int row = y; row < y + h; ++row) {
      auto* dst = frame + Video::width * row + x;
      for (int i = 0; i < w; ++i) dst[i] = rgb | 0xff000000;
    }
  }

  void text(int x, int y, const char* s, int size, Color color,
            bool exact = false, bool slanted = false) const {
    for (; *s; ++s, x += size * 6) {
      if (*s == ' ') continue;
      const auto* glyph = panel::glyph(*s, exact);
      if (!glyph) glyph = panel::glyph('?');
      for (int j = 0; j < 7; ++j) {
        for (int i = 0; i < 5; ++i) {
          if (!(glyph[j] & (16 >> i))) continue;
          if (slanted) {
            for (int k = 0; k < size; ++k)
              rect(x + i * size + ((7 - j) * size - k) / 4, y + j * size + k, size + 3, 1, color);
          } else {
            rect(x + i * size, y + j * size, size, size, color);
          }
        }
      }
    }
  }

  // Brushed aluminium with a transparent centre and two opposing bands of
  // diffraction colour. Draw once, then reuse the persistent CPU canvas.
  void disc() const {
    constexpr Color spectrum[] = {
        0xff9864, 0xfce5ac, 0x79f1c7, 0x93d4ff, 0xb399fa, 0xff97c9, 0xff9864};
    constexpr int cx = 386;
    for (int y = -286; y <= 286; ++y) {
      for (int x = -286; x <= 286; ++x) {
        const float radius = sqrtf(float(x * x + y * y));
        if (radius > 286) continue;
        const float a = atan2f(float(y), float(x));
        const float axis = cosf(a * 2 - 0.87f);
        const float shine = 0.5f + 0.5f * axis;
        const int r = int(radius);
        const Color steel = mix(0x303843, 0xc5d0d6, unsigned(shine * 250));
        Color col = 0x0c0f14;
        if (r >= 282) col = y < 0 ? 0x070a0f : 0x424750;
        else if (r >= 277) col = 0x15191f;
        else if (r >= 269 && int((a + 3.15f) * 80) % 5 == 0) col = 0x5e6872;
        else if (r >= 254) col = 0x080b0f;
        else if (r >= 251) col = steel;
        else if (r >= 245) col = mix(steel, 0x14202b, 100);
        else if (r >= 78) {
          const float hue = (a + 3.15f) * 3.8f + radius * 0.004f;
          const int index = int(hue) % 6;
          const Color iridescent = mix(spectrum[index], spectrum[index + 1],
                                       unsigned((hue - float(int(hue))) * 256));
          const float beam = shine * shine * shine;
          const unsigned reflection = unsigned(26 + beam * 194);
          const unsigned light = unsigned(60 + 92 * shine + 65 * fabsf(sinf(a * 3 - 1.3f)));
          col = mix(mix(0x101a2a, 0xd2e0e4, light), iridescent, reflection);
          if (r % 3 == 0) col = mix(col, 0x030813, 15);
          if (r == 81 || r == 86 || r == 241) col = mix(col, 0xffffff, 62);
        } else if (r >= 73 || (r >= 47 && r <= 49) || (r >= 28 && r <= 31)) {
          col = steel;
        } else if (r >= 32) {
          col = mix(steel, 0x1b2129, 176);
        }
        frame[(y + middle) * Video::width + cx + x] = 0xff000000 | col;
      }
    }
  }

  void background() const {
    for (int y = 0; y < Video::height; ++y)
      rect(0, y, Video::width, 1, mix(0x252b33, 0x0c0e12, unsigned(y * 256 / Video::height)));
    constexpr Color stripes[] = {0xff6948, amber, cream};
    for (int j = 0; j < 3; ++j) {
      for (int y = 0; y < 70; ++y)
        rect(left + 18 - y / 4 + j * 26, 73 + y, 19, 1, stripes[j]);
    }
    text(222, 78, "GHWOR", 10, 0x49423a, false, true);
    text(222, 73, "GHWOR", 10, cream, false, true);
    rect(577, 74, 2, 69, 0x545960);
    text(618, 91, "DISC SETUP", 5, amber);
    constexpr Color colors[] = {0x59ed90, 0xff625d, 0xffdc4a, 0x63adff, 0xff913e};
    for (int i = 0; i < 5; ++i) rect(right - 287 + 36 * i, 99, 24, 18, colors[i]);
    text(right - 85, 91, "PS5", 5, cream);
    rect(left, 186, right - left, 3, 0x444950);
    rect(left, 186, 205, 3, amber);
    rect(left, 860, right - left, 3, 0x444950);
    disc();
  }

  void meter(int y, int percent) const {
    if (percent > 100) percent = 100;
    const Color accent = percent == 100 ? mint : amber;
    rect(column, y, 832, 71, 0x393f49);
    rect(column + 2, y + 2, 828, 67, 0x090b10);
    for (int i = 0; i < 100; ++i) {
      const int x = column + 17 + i * 8;
      rect(x, y + 15, 6, 41, i < percent ? accent : 0x353b44);
      if (i < percent) rect(x, y + 15, 6, 5, mix(accent, cream, 106));
    }
    char number[12];
    snprintf(number, sizeof(number), "%d%%", percent);
    text(right - (6 * int(strlen(number)) - 1) * 9, y + 4, number, 9, accent);
  }

  void clear_message() const {
    // Refresh only the text and progress area. Preserve the disc and header.
    for (int y = 210; y < 850; ++y)
      rect(column, y, right - column, 1, frame[y * Video::width]);
    for (int y = 880; y < 1030; ++y)
      rect(left, y, right - left, 1, frame[y * Video::width]);
  }

  void graphics(render::Mode choice, render::Mode saved) const {
    clear_message();
    constexpr Color secondary = 0xc8d0d8;
    text(column, 240, "GRAPHICS", 8, cream);
    char line[64];
    snprintf(line, sizeof(line), "Saved   %s", render::preset(saved).label);
    text(right - int(strlen(line)) * 24, 255, line, 4, mint, true);
    const int x[] = {column + 42, 1084, 1264, 1500, 1662};
    const char* labels[] = {"Mode", "Output", "Filter", "Notes", "Stage"};
    for (int c = 0; c < 5; ++c) text(x[c], 346, labels[c], 4, secondary);
    for (unsigned i = 0; i < render::count; ++i) {
      const auto& p = render::presets[i];
      const bool selected = i == unsigned(choice);
      const int y = 392 + int(i) * 78;
      const Color fg = selected ? 0x17120c : cream;
      rect(column, y, right - column, 68, selected ? amber : 0x252b35);
      if (selected) text(column + 12, y + 23, ">", 3, fg);
      snprintf(line, sizeof(line), "%up", p.height);
      text(x[0], y + 20, p.label, 4, fg, true);
      text(x[1], y + 20, line, 4, fg, true);
      text(x[2], y + 20, p.filter, 4, fg, true);
      text(x[3] + 30, y + 20, "60", 4, fg);
      text(x[4] + 30, y + 20, p.full_scene ? "60" : "30", 4, fg);
    }
    const auto& p = render::preset(choice);
    text(column, 740, p.detail, 4, cream, true);
    text(column, 794, p.fsr ? "AMD FSR 1   /   FPS targets shown" : "FSR off   /   FPS targets shown", 4, secondary, true);
    text(left, 930, ">", 4, amber);
    text(left + 64, 930, "D-pad to choose     Cross to save and play     Circle to cancel", 4, cream, true);
  }

  void instrument(const guitar::PanelState& s) const {
    // This screen follows Disc Setup, so the existing background is static.
    clear_message();
    for (int y = 215; y < 834; ++y)
      rect(80, y, column - 80, 1, frame[y * Video::width]);
    for (int y = 80; y < 143; ++y)
      rect(615, y, 740, 1, frame[y * Video::width]);
    text(618, 91, "GUITAR SETUP", 5, amber);
    constexpr Color colors[] = {0x59ed90, 0xff625d, 0xffdc4a, 0x63adff, 0xff913e};
    constexpr char letter[] = "GRYBO";
    constexpr Color soft = 0xc8d0d8;
    text(left, 253, "INPUT MONITOR", 5, cream);
    for (unsigned n = 0; n < 5; ++n) {
      const int x = left + 113 * int(n);
      const bool down = s.frets & (1u << n);
      const char key[] = {letter[n], 0};
      rect(x, 341, 96, 113, colors[n]);
      if (!down) rect(x + 4, 345, 88, 105, 0x131921);
      text(x + 28, 367, key, 8, down ? 0x121720 : colors[n]);
    }
    for (int n = 0; n < 2; ++n) {
      const int x = left + 282*n;
      const bool on = s.strum == (n ? 1 : -1);
      rect(x, 492, 266, 73, on ? mint : 0x323c47);
      text(x + 24, 516, n ? "STRUM DOWN" : "STRUM UP", 3, on ? 0x18201e : soft);
    }
    for (int n = 0; n < 2; ++n) {
      const int y = 635 + 106*n;
      text(left, y, n ? "TILT" : "WHAMMY", 4, soft);
      rect(left + 169, y, 378, 25, 0x38434e);
      rect(left + 169, y, std::clamp(n ? s.tilt : s.whammy, 0, 255) * 378 / 255,
           25, n ? mint : amber);
    }
    const auto lines = [&](int x, int y, int size, const char* line, Color color, int limit) {
      Lines message(line, (right - x) / (size * 6), limit);
      for (int i = 0; i < message.count; ++i)
        text(x, y + i*size*10, message.text[i], size, color, size < 6);
    };
    lines(column, 250, 4, s.heading, mint, 1);
    lines(column, 329, 7, s.action, cream, 2);
    lines(column, 500, 4, s.detail, soft, 3);
    for (int i = 0; i < 10; ++i)
      rect(column + i*110, 660, 100, 13, unsigned(i) < s.stage ? mint :
           unsigned(i) == s.stage ? amber : 0x394452);
    lines(column, 718, 4, s.result, amber, 3);
    text(left, 926, ">", 4, amber);
    lines(left + 64, 907, 4, s.commands, cream, 2);
  }

  void message(const char* title, const char* detail, int percent, const char* hint) const {
    clear_message();
    const int size = title && strlen(title) > 22 ? 6 : 8;
    const Lines heading(title, (right - column) / (size * 6), 2);
    const Lines body(detail, (right - column) / 24, 3);
    const Lines tip(hint, (right - left - 65) / 24, 2);
    const int block = heading.count * size * 9 + body.count * 43 +
                      (body.count ? 24 : 0) + (percent >= 0 ? 142 : 0);
    int y = middle - block / 2;
    for (int i = 0; i < heading.count; ++i, y += size * 9)
      text(column, y, heading.text[i], size, cream);
    if (body.count) y += 24;
    for (int i = 0; i < body.count; ++i, y += 43)
      text(column, y, body.text[i], 4, 0xc8d0d8, true);
    if (percent >= 0) meter(y + 71, percent);
    y = tip.count == 2 ? 908 : 930;
    if (tip.count) text(left, y, ">", 4, amber);
    for (int i = 0; i < tip.count; ++i, y += 44)
      text(left + 64, y, tip.text[i], 4, cream, true);
  }
};
}  // namespace

bool InstallScreen::open() {
  if (const int rc = video_.open()) {
    fprintf(stderr, "[GHWoR] Installer display open failed (0x%08x)\n", unsigned(rc));
    return false;
  }
  Panel{video_.pixels()}.background();
  return true;
}

void InstallScreen::show(const char* title, const char* detail, int percent, const char* hint) {
  if (!video_.pixels()) return;
  Panel{video_.pixels()}.message(title, detail, percent, hint);
  flip();
}

void InstallScreen::graphics(render::Mode choice, render::Mode saved) {
  if (!video_.pixels()) return;
  Panel{video_.pixels()}.graphics(choice, saved);
  flip();
}

void InstallScreen::instrument(const guitar::PanelState& state) {
  if (!video_.pixels()) return;
  Panel{video_.pixels()}.instrument(state);
  flip();
}

void InstallScreen::flip() {
  if (const int rc = video_.present()) {
    fprintf(stderr, "[GHWoR] Installer display flip failed (0x%08x)\n", unsigned(rc));
    close();
  }
}

void InstallScreen::close() {
  video_.close();
}
}  // namespace gh

#include "gh/panel_font.h"
#include "gh/graphics.h"
#include "gh/diagnostic.h"
#include "gh/video.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace gh {
namespace {
using Color = uint32_t;
constexpr Color cream = 0xfff3da, amber = 0xffb748, mint = 0x7bfada;
constexpr Color grey = 0xb6bdc5, ink = 0x0b0d11, rail = 0x494e56;
constexpr int left = 96, split = 1364, strip = 1424, right = 1824;
constexpr size_t surface_bytes = Video::width * Video::height * sizeof(Color);
constexpr Color fret_colors[] = {0x59ed90, 0xff625d, 0xffdc4a, 0x63adff, 0xff913e};
constexpr const char* fret_names[] = {"GREEN", "RED", "YELLOW", "BLUE", "ORANGE"};

Color blend(Color a, Color b, unsigned n) {
  constexpr Color rb = 0xff00ff, g = 0x00ff00;
  return (((a & rb) * (256 - n) + (b & rb) * n) >> 8 & rb) |
         (((a & g) * (256 - n) + (b & g) * n) >> 8 & g);
}

using panel::glyph;

int length(const char* s, int size) {
  return (6 * static_cast<int>(strlen(s)) - 1) * size;
}

struct Canvas {
  Color* pixels;

  void rect(int x, int y, int w, int h, Color color) const {
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (w <= 0 || h <= 0 || x >= Video::width || y >= Video::height) return;
    if (w > Video::width - x) w = Video::width - x;
    if (h > Video::height - y) h = Video::height - y;
    for (int j = 0; j < h; ++j) {
      auto* row = pixels + (y + j) * Video::width + x;
      for (int i = 0; i < w; ++i) row[i] = 0xff000000 | color;
    }
  }

  void box(int x, int y, int w, int h, int radius, Color a, Color b) const {
    for (int i = 0; i < h; ++i) {
      const int edge = i < h / 2 ? i : h - 1 - i;
      const int dy = edge < radius ? radius - edge : 0;
      const int inset = radius - static_cast<int>(sqrtf(float(radius * radius - dy * dy)) + 0.5f);
      rect(x + inset, y + i, w - 2 * inset, 1, blend(a, b, unsigned(256 * i / h)));
    }
  }

  void dot(int x, int y, int r, Color a, Color b) const {
    box(x - r, y - r, 2 * r + 1, 2 * r + 1, r, a, b);
  }

  void line(float x, float y, float dx, float dy, int r, Color color) const {
    const int steps = static_cast<int>(fabsf(dx) + fabsf(dy)) + 1;
    for (int i = 0; i <= steps; ++i) {
      const float t = float(i) / float(steps);
      dot(int(x + t * dx + 0.5f), int(y + t * dy + 0.5f), r, color, color);
    }
  }

  void text(int x, int y, int scale, const char* s, Color color, bool slant = false) const {
    for (; *s; ++s, x += 6 * scale) {
      const uint8_t* g = glyph(*s);
      if (!g) continue;
      for (int j = 0; j < 7; ++j) {
        for (int i = 0; i < 5; ++i) {
          if (!(g[j] & (16 >> i))) continue;
          const int xx = x + scale * i, yy = y + scale * j;
          if (!slant) {
            rect(xx, yy, scale, scale, color);
          } else {
            for (int k = 0; k < scale; ++k)
              rect(xx + ((7 - j) * scale - k) / 4, yy + k, scale + 3, 1, color);
          }
        }
      }
    }
  }

  void center(int x, int y, int size, const char* s, Color col) const {
    text(x - length(s, size) / 2, y, size, s, col);
  }

  void end(int x, int y, int size, const char* s, Color col) const {
    text(x - length(s, size), y, size, s, col);
  }

  void label(int x, int y, int end_x, const char* s) const {
    text(x, y, 4, s, cream);
    const int start = x + length(s, 4) + 24;
    rect(start, y + 13, end_x - start, 2, rail);
  }

  void lamp(int x, int y, Color color, bool lit) const {
    dot(x, y, 13, ink, rail);
    dot(x, y, 10, ink, ink);
    dot(x, y, 8, lit ? 0xffffff : 0x4b525c, lit ? color : 0x292f36);
  }
};

void screw(Canvas c, int x, int y) {
  c.dot(x, y, 11, 0x07090b, rail);
  c.dot(x, y, 8, 0x787e83, 0x282d34);
  c.line(float(x - 4), float(y + 4), 8, -8, 1, ink);
}

void key(Canvas c, int n, bool pressed) {
  const int x = 254 + n * 238;
  const int y = pressed ? 305 : 293;
  const Color color = fret_colors[n];
  const Color dark = blend(ink, color, 62);
  c.box(x - 106, 281, 212, 176, 25, 0x050607, 0x59606a);
  c.box(x - 103, 283, 206, 170, 23, 0x0b0e10, 0x040406);
  c.box(x - 96, y, 192, 445 - y, 18, color, dark);
  c.box(x - 96, y, 192, 130, 18, pressed ? 0xffffff : color, color);
  c.box(x - 92, y + 5, 184, 121, 15, pressed ? blend(color, cream, 58) : dark,
        pressed ? color : blend(ink, color, 34));
  c.rect(x - 63, y + 14, 126, 3, pressed ? cream : blend(color, dark, 168));
  c.center(x, y + 52, 4, fret_names[n], pressed ? ink : color);
  c.box(x - 30, y + 100, 60, 8, 4, pressed ? ink : dark, pressed ? dark : ink);
  if (pressed) c.box(x - 25, y + 102, 50, 4, 2, 0xffffff, cream);
}

void fretboard(Canvas c) {
  c.label(left, 210, split, "MAIN FRETS");
  c.box(left, 259, split - left, 222, 16, 0x787f87, 0x040506);
  c.box(left + 2, 261, split - left - 4, 216, 14, ink, 0x34373c);
  for (int j = 0; j < 6; ++j) {
    const int y = 303 + j * 26;
    c.rect(left + 8, y, split - left - 16, 2 + j / 2, 0x4e5155);
    c.rect(left + 8, y, split - left - 16, 1, 0x949394);
    c.rect(left + 8, y + 2 + j / 2, split - left - 16, 1, ink);
  }
  for (int i = 0; i < 4; ++i) {
    const int x = 371 + i * 238;
    c.box(x - 4, 270, 9, 197, 4, 0xa1998a, 0x6c675d);
    c.rect(x - 2, 273, 2, 190, 0xccc4b0);
  }
  screw(c, 119, 282);
  screw(c, 119, 457);
  screw(c, 1341, 282);
  screw(c, 1341, 457);
  c.text(left, 524, 3, "SOLO", grey);
  for (int i = 0; i < 5; ++i) {
    key(c, i, false);
    const int x = 254 + i * 238;
    c.box(x - 68, 516, 136, 37, 10, 0x040507, 0x50555c);
    c.box(x - 64, 519, 128, 30, 8, blend(ink, fret_colors[i], 55), ink);
    c.rect(x - 44, 532, 88, 4, blend(ink, fret_colors[i], 108));
  }
}

// The scale is an ellipse. Tick marks and needles use the same polar mapping.
void meter_mark(Canvas c, int cx, float fraction, int start, int end, int radius, Color col) {
  const float angle = (fraction - 0.5f) * 2.25f;
  const float dx = 1.59f * sinf(angle), dy = -cosf(angle);
  c.line(float(cx) + dx * float(start), 866.0f + dy * float(start),
         dx * float(end - start), dy * float(end - start), radius, col);
}

void meter(Canvas c, int cx, const char* label) {
  c.label(cx - 305, 607, cx + 144, label);
  c.box(cx - 305, 657, 610, 246, 19, 0x686b70, 0x101114);
  c.box(cx - 302, 660, 604, 240, 17, ink, 0x26262a);
  c.box(cx - 287, 673, 574, 214, 10, 0x95785a, 0xb89863);
  c.box(cx - 287, 686, 574, 191, 8, 0xffefc0, 0xf2cc84);
  for (int i = 0; i <= 100; ++i) {
    const Color col = i < 80 ? 0x39302b : 0xb43824;
    meter_mark(c, cx, float(i) / 100, 127, (i % 10 == 0 ? 145 : (i % 5 == 0 ? 139 : 133)),
               i % 5 == 0 ? 2 : 1, col);
    if (i % 20 == 0) {
      const float a = (float(i) / 100 - 0.5f) * 2.25f;
      char label_text[8];
      snprintf(label_text, sizeof(label_text), "%d", i);
      c.center(cx + int(266 * sinf(a)), 857 - int(163 * cosf(a)), 3, label_text, col);
    }
  }
  c.center(cx, 784, 3, "%", 0x866740);
  c.rect(cx - 270, 869, 540, 2, 0x9f763e);
}

void needle(Canvas c, int cx, int value) {
  const float fraction = float(value) / 100.0f;
  meter_mark(c, cx + 3, fraction, 0, 135, 3, 0xaf8a55);
  meter_mark(c, cx, fraction, 0, 138, 2, 0xb63320);
  c.dot(cx, 865, 21, 0x49423b, 0x19191b);
  c.dot(cx, 865, 13, 0x151719, 0x2e3033);
  c.dot(cx, 865, 5, 0xc1b393, 0x636061);
  char text[12];
  snprintf(text, sizeof(text), "%d%%", value);
  c.end(cx + 305, 603, 5, text, amber);
}

void rocker(Canvas c, const Diagnostic& d) {
  const bool up = d.state.up || d.now < d.up_until;
  const bool down = d.state.down || d.now < d.down_until;
  const int offset = (int(down) - int(up)) * 14;
  c.box(strip, 259, right - strip, 222, 16, 0x06070a, rail);
  c.box(strip + 3, 262, right - strip - 6, 215, 13, 0x090c0f, 0x1a1b1e);
  for (int i = 0; i < 2; ++i) {
    const bool lit = i == 0 ? up : down;
    const int y = i == 0 ? 302 : 436;
    const Color color = lit ? amber : grey;
    for (int k = 0; k < 16; ++k) {
      c.rect(strip + 46 - k, y + (i == 0 ? k - 8 : 8 - k), 1 + k * 2, 2, color);
    }
    c.text(strip + 82, y - 10, 3, i == 0 ? "UP" : "DOWN", color);
    char strums[16];
    snprintf(strums, sizeof(strums), "%04u", i == 0 ? d.up : d.down);
    c.end(right - 30, y - 14, strlen(strums) > 8 ? 3 : 4, strums, color);
  }
  c.box(strip + 24, 346 + offset, 352, 58, 11, 0x050608, ink);
  c.box(strip + 25, 340 + offset, 350, 54, 10, up || down ? amber : 0x777b82, 0x2b2d31);
  c.box(strip + 29, 346 + offset, 342, 44, 7, 0x51565b, 0x222529);
  for (int k = 0; k < 3; ++k) {
    c.rect(strip + 48, 354 + offset + k * 10, 304, 3, ink);
    c.rect(strip + 48, 357 + offset + k * 10, 304, 2, 0x6a7076);
  }
  c.text(strip, 524, 3, "BUTTONS", grey);
  char bits[16];
  snprintf(bits, sizeof(bits), "0X%04X", unsigned(to_xinput(d.state).buttons));
  c.end(right, 521, 4, bits, mint);
}

void button(Canvas c, int x, int y, int w, const char* label, bool pressed) {
  c.box(x, y, w, 70, 10, pressed ? cream : rail, ink);
  c.box(x + 2, y + 2, w - 4, 62, 9, pressed ? amber : 0x2e3238, pressed ? 0xf48a27 : 0x1f2227);
  c.lamp(x + 34, y + 33, amber, pressed);
  c.text(x + 66, y + 23, 3, label, pressed ? ink : cream);
}

void heading(Canvas c) {
  // Three offset slashes create a stencilled, tricolour amp badge.
  for (int j = 0; j < 3; ++j) {
    constexpr Color stripes[] = {0xff6948, amber, cream};
    for (int i = 0; i < 70; ++i) c.rect(left + 18 - i / 4 + j * 26, 73 + i, 19, 1, stripes[j]);
  }
  c.text(222, 78, 10, "FRET", 0x49423a, true);
  c.text(492, 78, 10, "TEST", 0x673e23, true);
  c.text(222, 73, 10, "FRET", cream, true);
  c.text(492, 73, 10, "TEST", amber, true);
  c.rect(792, 74, 2, 70, rail);
  c.text(831, 78, 3, "GHWOR", cream);
  c.text(831, 119, 3, "PS5 INPUT", grey);
  c.rect(left, 176, right - left, 3, rail);
  c.rect(left, 176, 205, 3, amber);
}
}  // namespace

void Diagnostic::sample(uint64_t ms, uint16_t vid, uint16_t pid, const GuitarState& input) {
  name = guitar_name(vid, pid);
  if (input.up && !state.up) { ++up; up_until = ms + 90; }
  if (input.down && !state.down) { ++down; down_until = ms + 90; }
  state = input;
  last_report = ms;
  ++reports;
}

bool Diagnostic::tick(uint64_t ms, bool connected, bool pad_options, const char* usb_status) {
  now = ms;
  status = usb_status;
  if (!connected) {
    state = {};
    name = nullptr;
    up_until = down_until = 0;
  } else {
    idle_exit = now + 120000;
  }
  // A receiver unplugged while Options is down may take two seconds to time
  // out. Only count fresh reports toward a deliberate exit.
  const bool pressed = pad_options || (state.start && now - last_report < 250);
  if (pressed && !holding) hold_started = now;
  holding = pressed;
  return (!connected && now >= idle_exit) || (holding && now - hold_started >= 2000);
}

void Diagnostic::draw_panel(uint32_t* panel) {
  Canvas c{panel};
  // Subtle brushed metal texture. This is drawn once, outside the frame loop.
  uint32_t noise = 74747;
  for (int y = 0; y < Video::height; ++y) {
    const Color base = blend(0x252b33, 0x0c0e12, unsigned(y * 256 / Video::height));
    for (int x = 0; x < Video::width; ++x) {
      noise = noise * 1664525u + 1013904223u;
      const unsigned grain = (noise >> 30) + (y % 4 == 0 ? 2u : 0u);
      panel[y * Video::width + x] = 0xff000000 | (base + grain * 0x010101);
    }
  }
  heading(c);
  fretboard(c);
  c.label(strip, 210, right, "STRUM BAR");
  meter(c, 401, "WHAMMY");
  meter(c, 1059, "TILT");
  c.label(strip, 607, right, "CONTROLS");
  c.rect(left, 941, right - left, 3, rail);
  c.text(left, 978, 3, "REPORTS", grey);
  c.text(1295, 978, 3, "HOLD", grey);
  c.box(1386, 965, 162, 46, 7, 0x686b70, 0x39404a);
  c.box(1388, 967, 158, 42, 6, 0x292e36, 0x17191e);
  c.end(right, 978, 3, "2 SEC TO EXIT", grey);
}

void Diagnostic::draw(uint32_t* frame, const uint32_t* panel) const {
  memcpy(frame, panel, surface_bytes);
  Canvas c{frame};
  const char* title = name ? name : access_denied ? "USB INPUT DENIED" : "CONNECT USB GUITAR";
  const int font = length(title, 5) > 745 ? 4 : 5;
  const Color light = name ? mint : amber;
  c.lamp(right - length(title, font) - 34, 92, light, name || now % 1000 < 500);
  c.end(right, 76, font, title, light);
  c.end(right, 123, length(status, 3) > 810 ? 2 : 3, status, grey);

  for (int i = 0; i < 5; ++i) {
    if (state.frets & (1 << i)) key(c, i, true);
    if (state.solo_frets & (1 << i)) {
      const int x = 254 + i * 238;
      c.box(x - 64, 519, 128, 30, 8, blend(fret_colors[i], cream, 80), fret_colors[i]);
      c.rect(x - 44, 532, 88, 4, ink);
    }
  }
  rocker(c, *this);
  const auto pad = to_xinput(state);
  needle(c, 401, ((int(pad.thumb_rx) + 32768) * 100 + 32767) / 65535);
  needle(c, 1059, pad.thumb_ry > 0 ? (int(pad.thumb_ry) * 100 + 16383) / 32767 : 0);
  const char* pause = state.xusb_axes ? "START" : "OPTIONS";
  c.center(1467, 978, 3, pause, cream);
  button(c, strip, 657, 400, "STAR POWER", state.back || state.p1);
  button(c, strip, 744, 400, pause, state.start);
  button(c, strip, 831, 190, "LEFT", state.left);
  button(c, strip + 210, 831, 190, "RIGHT", state.right);

  char s[48];
  snprintf(s, sizeof(s), "%08u", reports);
  c.text(256, 975, 4, s, cream);
  if (name) {
    snprintf(s, sizeof(s), "RAW  /  WHAMMY %03d   TILT %03d", int(state.whammy), int(state.tilt));
    c.center(865, 978, 3, s, grey);
  } else {
    const unsigned seconds = now < idle_exit ? unsigned((idle_exit - now + 999) / 1000) : 0;
    snprintf(s, sizeof(s), "AUTO EXIT IN %u:%02u", seconds / 60, seconds % 60);
    c.center(865, 978, 3, s, amber);
  }
  if (holding) {
    const int progress = int((now - hold_started) * 534 / 2000);
    c.rect(1290, 1016, 534, 5, rail);
    c.rect(1290, 1016, progress > 534 ? 534 : progress, 5, amber);
  }
}

}  // namespace gh

#ifndef GH_DIAGNOSTIC_PREVIEW
#include "gh/usb.h"
#ifdef GH_NATIVE_APP
#include "ps5_instrument.h"
#endif

extern "C" {
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int sceUserServiceGetForegroundUser(int*);
int sceUserServiceTerminate();
int scePadInit();
int scePadOpen(int, int, int, const void*);
int scePadGetHandle(int, int, int);
int scePadClose(int);
int scePadReadState(int, void*);
uint64_t sceKernelGetProcessTime();
int sceKernelUsleep(unsigned);
}

#ifdef GH_NATIVE_APP
// The installer and game share this process and its pad service.
extern "C" int __real_scePadInit();
extern "C" int __wrap_scePadInit() {
  static const int rc = __real_scePadInit();
  return rc;
}
#endif

namespace {
// The DualSense is an optional way out when a guitar cannot be opened.
struct ExitPad {
  int handle = -1;
  bool owned = false;
  bool service = sceUserServiceInitialize(nullptr) == 0;
  bool ready = scePadInit() >= 0;
  uint64_t retry_at = 0;

  void close() {
    if (owned && handle >= 0) scePadClose(handle);
    owned = false;
    handle = -1;
  }

  ~ExitPad() {
    close();
    if (service) sceUserServiceTerminate();
  }

  bool read(uint64_t ms, uint32_t& buttons, int user = -1) {
    if (!ready) return false;
    if (handle < 0) {
      if (ms < retry_at) return false;
      retry_at = ms + 1000;
      if (user < 0 && (sceUserServiceGetInitialUser(&user) < 0 || user < 0)) {
        if (sceUserServiceGetForegroundUser(&user) < 0 || user < 0) return false;
      }
      handle = scePadOpen(user, 0, 0, nullptr);
      owned = handle >= 0;
      if (!owned) handle = scePadGetHandle(user, 0, 0);
      if (handle < 0) return false;
    }
    // Button bits at 0 and the connection flag at 0x4c, plus space for the
    // other controls and any future extension of the 120-byte sample.
    alignas(16) uint32_t sample[64]{};
    if (scePadReadState(handle, sample) != 0 || !sample[0x4c / 4]) {
      close();
      return false;
    }
    constexpr uint32_t intercepted = 0x80000000u;
    if (sample[0] & intercepted) return false;
    buttons = sample[0];
    return true;
  }

  bool pressed(uint64_t ms, uint32_t mask, int user = -1) {
    uint32_t buttons;
    return read(ms, buttons, user) && (buttons & mask) == mask;
  }
};
}  // namespace

#ifdef GH_NATIVE_APP
std::optional<gh::render::Mode> gh::choose_graphics(
    int user, render::Mode initial, const std::function<void(render::Mode)>& show) {
  constexpr uint32_t options = 8, cross = 0x4000, circle = 0x2000;
  constexpr uint32_t back = 0x80 | 0x10, next = 0x20 | 0x40; // left/up and right/down
  ExitPad pad;
  auto index = static_cast<unsigned>(initial);
  bool open = false;
  uint32_t previous = ~0u;
  auto deadline = sceKernelGetProcessTime() + 2000000;
  while (sceKernelGetProcessTime() < deadline) {
    uint32_t state{};
    if (!pad.read(sceKernelGetProcessTime() / 1000, state, user)) {
      previous = ~0u;
    } else if (!open && (state & options)) {
      open = true;
      previous = state;
      show(initial);
      deadline = sceKernelGetProcessTime() + 45000000;
    } else if (open) {
      const uint32_t press = state & ~previous;
      previous = state;
      if (press & circle) return std::nullopt;
      if (press & cross) return render::Mode(index);
      if (bool(press & back) != bool(press & next)) {
        index = (index + ((press & next) ? 1 : render::count - 1)) % render::count;
        show(render::Mode(index));
        deadline = sceKernelGetProcessTime() + 45000000;
      }
    }
    sceKernelUsleep(16000);
  }
  return std::nullopt;
}
#endif

bool gh::fret_test_requested() {
  ExitPad pad;
  const uint64_t start = sceKernelGetProcessTime();
  while (sceKernelGetProcessTime() - start < 2300000) {
    if (pad.pressed((sceKernelGetProcessTime() - start) / 1000, 0x1000)) return true;
    sceKernelUsleep(16000);
  }
  return false;
}

gh::SetupAction gh::wait_for_setup_action() {
  constexpr uint32_t cross = 0x4000, triangle = 0x1000;
  ExitPad pad;
  bool armed = false;
  for (;;) {
    uint32_t buttons;
    if (pad.read(sceKernelGetProcessTime() / 1000, buttons)) {
      const uint32_t action = buttons & (cross | triangle);
      if (armed && action == cross) return SetupAction::retry;
      if (armed && action == triangle) return SetupAction::fret_test;
      armed = action == 0;
    } else {
      armed = false;
    }
    sceKernelUsleep(32000);
  }
}

bool gh::import_rc3_requested(int launch_user) {
  // Only the launch user's DualSense can opt into importing the old shared save.
  ExitPad pad;
  const uint64_t start = sceKernelGetProcessTime();
  uint64_t held = 0;
  while (sceKernelGetProcessTime() - start < 8000000) {
    const auto elapsed = sceKernelGetProcessTime() - start;
    if (!pad.pressed(elapsed / 1000, 0x8000, launch_user)) held = elapsed;
    else if (elapsed - held >= 1000000) return true;
    sceKernelUsleep(16000);
  }
  return false;
}

int gh::run_fret_test(gh::Video& video, const std::function<void(const char*)>& log) {
  int rc = video.open();
  if (rc) {
    fprintf(stderr, "Fret Test display open failed (0x%08x)\n", unsigned(rc));
    return 1;
  }
  auto* panel = static_cast<uint32_t*>(malloc(gh::surface_bytes));
  if (!panel) return 1;
  gh::Diagnostic diagnostic;
  gh::Diagnostic::draw_panel(panel);
  gh::UsbGuitar guitar;
#ifdef GH_NATIVE_APP
  gh::guitar::Pads pads;
  int primary = -1, chosen = -1;
  sceUserServiceGetInitialUser(&primary);
#else
  ExitPad pad;
#endif
  char previous[320]{};
  const uint64_t started = sceKernelGetProcessTime();
  for (;;) {
    const uint64_t ms = (sceKernelGetProcessTime() - started) / 1000;
    gh::UsbReport report;
    // Count fast repeated strums even if both edges arrive in the same frame.
    for (int n = 0; n < 64 && guitar.poll(report); ++n) {
      gh::GuitarState input;
      if (gh::decode_guitar(report.vid, report.pid, report.data, report.size, input))
        diagnostic.sample(ms, report.vid, report.pid, input);
    }
    const char* status = guitar.status();
    bool connected = guitar.connected(), exit = false;
#ifdef GH_NATIVE_APP
    pads.update(ms, primary);
    for (int i = 0; i < gh::guitar::kPadSources; ++i) {
      const auto& reader = pads.pad[i];
      if (reader.connected && !reader.intercepted && reader.sample.start) exit = true;
      if (i == chosen && (!reader.connected || connected)) chosen = -1;
      if (chosen < 0 && !connected && reader.connected && !reader.intercepted &&
          (reader.instrument || gh::guitar::confirm_buttons(reader.sample))) chosen = i;
    }
    if (!connected && chosen >= 0) {
      const auto& reader = pads.pad[chosen];
      diagnostic.sample(ms, 0, 0, reader.sample);
      diagnostic.name = "PlayStation guitar";
      status = reader.instrument ? "Receiving via PS5 guitar" : "Receiving via PS5 buttons";
      connected = true;
    } else if (!connected && guitar.access_denied()) {
      status = "Try green + orange and strum down for PS5 buttons";
    }
#else
    exit = pad.pressed(ms, 8);
#endif
    diagnostic.access_denied = !connected && guitar.access_denied();
    if (log) {
      char line[320];
      snprintf(line, sizeof(line), "[Fret Test] %s%s%s", status,
               *guitar.details() ? " | " : "", guitar.details());
      if (strcmp(line, previous)) {
        log(line);
        strcpy(previous, line);
      }
    }
    if (diagnostic.tick(ms, connected, exit, status)) break;
    diagnostic.draw(video.pixels(), panel);
    rc = video.present();
    if (rc) {
      fprintf(stderr, "Fret Test display flip failed (0x%08x)\n", unsigned(rc));
      break;
    }
  }
  if (log) {
    char line[128];
    snprintf(line, sizeof(line), "[Fret Test] reports=%u up=%u down=%u", diagnostic.reports,
             diagnostic.up, diagnostic.down);
    log(line);
  }
  free(panel);
  return rc ? 1 : 0;
}
#ifndef GH_NATIVE_APP
int main() {
  gh::Video video;
  return gh::run_fret_test(video);
}
#endif
#endif

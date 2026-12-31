#include "gh/registration.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace gh::guitar {
const char* method_name(Method method) {
  switch (method) {
    case Method::usb: return "USB";
    case Method::hid: return "System HID";
    case Method::fs: return "USB FS";
    case Method::usbd: return "USBD";
    case Method::instrument: return "PS5 guitar";
    case Method::buttons: return "PS5 buttons";
    default: return "Auto";
  }
}

Method method_for(UsbRoute route) {
  if (route == UsbRoute::hid) return Method::hid;
  if (route == UsbRoute::fs) return Method::fs;
  return route == UsbRoute::usbd ? Method::usbd : Method::usb;
}

UsbRoute Config::usb_route() const {
  if (method == Method::hid) return UsbRoute::hid;
  if (method == Method::fs) return UsbRoute::fs;
  return method == Method::usbd ? UsbRoute::usbd : UsbRoute::direct;
}

void Config::calibrate(GuitarState& state) const {
  if (state.xusb_axes) return;
  if (bar && whammy_max >= whammy_min + 80) {
    const int span = whammy_max - whammy_min;
    state.whammy = static_cast<int16_t>(std::clamp((int(state.whammy) - whammy_min)
                                                 * 255 / span, 0, 255));
  }
  if (tilt && tilt_rest && tilt_rest < 120) {
    state.tilt = static_cast<int16_t>(std::clamp((int(state.tilt) - tilt_rest)
                                               * 255 / (255 - tilt_rest), 0, 255));
  }
}

namespace {
bool valid(const Config& c) {
  if (c.method < Method::usb || c.method > Method::buttons ||
      c.whammy_max < c.whammy_min + 80 || c.tilt_rest >= 120) return false;
  if (c.button_user < 0 || c.button_user == 0xff ||
      (c.button_user && c.method != Method::buttons) || (c.special_port && !c.button_user))
    return false;
  if (c.native()) return !c.vid && !c.pid;
  if (c.method == Method::hid && is_xbox_guitar(c.vid, c.pid)) return false;
  return guitar_name(c.vid, c.pid) != nullptr;
}
}  // namespace

// Keep v1 for all existing readers. New button registrations need the local
// PS5 player and port kind because login order, handles and slots can change.
// This is a control preference, not a hardware ID. Never log the player ID.
bool save(const std::filesystem::path& root, const Config& c) {
  if (!valid(c)) return false;
  const auto user = uint32_t(c.button_user);
  const uint8_t data[] = {'G','H','G',uint8_t(user ? 2 : 1), uint8_t(c.method), uint8_t(c.vid), uint8_t(c.vid >> 8),
      uint8_t(c.pid), uint8_t(c.pid >> 8), c.whammy_min, c.whammy_max, c.tilt_rest,
      uint8_t(c.bar), uint8_t(c.tilt), uint8_t(c.power),
      uint8_t(user), uint8_t(user >> 8), uint8_t(user >> 16), uint8_t(user >> 24), uint8_t(c.special_port)};
  const size_t size = user ? sizeof(data) : 15;
  auto tmp = root / "guitar.cfg.tmp";
  auto target = root / "guitar.cfg";
  FILE* file = std::fopen(tmp.c_str(), "wb");
  if (!file) return false;
  const bool written = std::fwrite(data, 1, size, file) == size;
  if (!std::fclose(file) && written && !std::rename(tmp.c_str(), target.c_str())) return true;
  std::remove(tmp.c_str());
  return false;
}

Config load(const std::filesystem::path& root) {
  uint8_t data[21]{};
  FILE* file = std::fopen((root / "guitar.cfg").c_str(), "rb");
  if (!file) return {};
  const auto size = std::fread(data, 1, sizeof(data), file);
  const bool ok = std::feof(file) && !std::ferror(file);
  std::fclose(file);
  const bool v1 = size == 15 && data[3] == 1;
  const bool v2 = size == 20 && data[3] == 2;
  if (!ok || (!v1 && !v2) || std::memcmp(data, "GHG", 3) ||
      data[12] > 1 || data[13] > 1 || data[14] > 1)
    return {};
  Config c{Method(data[4]), uint16_t(data[5] | (data[6] << 8)), uint16_t(data[7] | (data[8] << 8)),
           data[9], data[10], data[11], bool(data[12]), bool(data[13]), bool(data[14])};
  if (v2) {
    if (data[18] > 0x7f || data[19] > 1) return {};
    c.button_user = data[15] | (data[16] << 8) | (data[17] << 16) | (data[18] << 24);
    if (!c.button_user) return {};
    c.special_port = data[19] != 0;
  }
  return valid(c) ? c : Config{};
}

GuitarState from_pad(uint32_t b) {
  GuitarState s;
  if (b & 0x80000000u) return s;
  constexpr uint32_t masks[] = {0x4000, 0x2000, 0x1000, 0x8000, 0x400};
  for (int i = 0; i < 5; ++i)
    if (b & masks[i]) s.frets |= 1u << i;
  s.up = b & 0x10;
  s.down = b & 0x40;
  s.left = b & 0x80;
  s.right = b & 0x20;
  s.start = b & 8;
  s.p1 = b & (0x100000 | 4);  // Touchpad or R3, including default P1
  return s;
}

bool add_instrument(const uint8_t* p, size_t length, GuitarState& s) {
  if (!p || length < 13 || p[0] != 1 || p[1] || p[2] || p[3] || p[4] != 1 ||
      ((p[11] | p[12]) & 0xe0)) return false;
  s.whammy = p[9];
  s.tilt = p[10];
  // Some controllers supply only the ordinary button flags.
  if (p[11] || p[12]) {
    s.frets = p[11];
    s.solo_frets = p[12];
  }
  return true;
}

const char* instruction(Step step) {
  switch (step) {
    case Step::green: return "Press green";
    case Step::red: return "Press red";
    case Step::yellow: return "Press yellow";
    case Step::blue: return "Press blue";
    case Step::orange: return "Press orange";
    case Step::up: return "Strum up";
    case Step::down: return "Strum down";
    case Step::chord: return "Green + red + strum down";
    case Step::bar: return "Press and release whammy";
    case Step::tilt: return "Raise and lower the neck";
    case Step::review: return "Review controls";
  }
  return "";
}

void Check::sample(const GuitarState& s, uint64_t ms) {
  if (reports && ms >= last_ms) largest_gap = std::max(largest_gap, ms - last_ms);
  last_ms = ms;
  ++reports;
  const unsigned held = s.frets | s.solo_frets;
  const bool neutral = !held && !s.up && !s.down;
  state = s;
  start |= s.start;
  power |= s.back || s.p1;
  solo |= s.solo_frets != 0;
  if (step == Step::review) return;
  if (step < Step::bar) {
    if (neutral) {
      released = true;
      bar_peak = bar_rest = s.whammy;
      tilt_peak = tilt_rest = s.tilt;
      return;
    }
    if (!released) return;
    bool correct = false;
    if (step <= Step::orange)
      correct = !s.up && !s.down && held == (1u << unsigned(step));
    else if (step == Step::up) correct = s.up && !s.down && !held;
    else if (step == Step::down) correct = s.down && !s.up && !held;
    else correct = held == 3 && s.down && !s.up;
    if (correct) {
      released = false;
      step = Step(unsigned(step) + 1);
    }
    return;
  }
  if (!neutral) return;
  released = true;
  if (step == Step::bar) {
    bar_peak = std::max(bar_peak, int(s.whammy));
    const int range = bar_peak - bar_rest;
    motion |= range >= (s.xusb_axes ? 20000 : 80);
    if (motion && s.whammy <= bar_rest + range / 5) {
      bar = true;
      skip_motion();
    }
  } else if (step == Step::tilt) {
    tilt_peak = std::max(tilt_peak, int(s.tilt));
    const int range = tilt_peak - tilt_rest;
    motion |= range >= (s.xusb_axes ? 10000 : 48);
    if (motion && s.tilt <= tilt_rest + range / 3) {
      tilt = true;
      skip_motion();
    }
  }
}

void Check::skip_motion() {
  motion = false;
  if (step == Step::bar) step = Step::tilt;
  else if (step == Step::tilt) step = Step::review;
}

Config Check::settings(Method method, uint16_t vid, uint16_t pid) const {
  Config config;
  if (!playable()) return config;
  config.method = method;
  config.vid = vid;
  config.pid = pid;
  config.bar = bar;
  config.tilt = tilt;
  config.power = power;
  if (!state.xusb_axes) {
    if (bar && bar_peak - bar_rest >= 80) {
      config.whammy_min = uint8_t(bar_rest);
      config.whammy_max = uint8_t(bar_peak);
    }
    if (tilt && tilt_rest > 0 && tilt_rest < 120) config.tilt_rest = uint8_t(tilt_rest);
  }
  return config;
}
}  // namespace gh::guitar

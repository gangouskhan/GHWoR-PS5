#pragma once

#include "gh/guitar.h"
#include "gh/usb.h"
#include <filesystem>
#include <cstdint>

namespace gh {
class InstallScreen;
struct Profile;

namespace guitar {
enum class Method : uint8_t { none, usb, fs, usbd, hid, instrument, buttons };
const char* method_name(Method method);
Method method_for(UsbRoute route);

struct Config {
  Method method = Method::none;
  uint16_t vid = 0, pid = 0;
  uint8_t whammy_min = 0, whammy_max = 255;
  uint8_t tilt_rest = 0;
  bool bar = false, tilt = false, power = false;
  // Only a completed PS5 buttons test can assign an ordinary pad. Zero
  // denotes a v1 registration, which didn't record the local player.
  int32_t button_user = 0;
  bool special_port = false;
  bool operator==(const Config&) const = default;
  bool native() const { return method == Method::buttons || method == Method::instrument; }
  void calibrate(GuitarState& state) const;
  UsbRoute usb_route() const;
};
bool save(const std::filesystem::path& root, const Config& config);
Config load(const std::filesystem::path& root);

// The PS5's standard buttons are also present on PlayStation guitars.
// Never use this conversion to decide whether a pad is a guitar.
GuitarState from_pad(uint32_t buttons);
// Read only the known prefix of a parsed instrument sample. Ordinary pads,
// drums, invalid samples and future layouts must never supply axis data.
bool add_instrument(const uint8_t* bytes, size_t length, GuitarState& out);

enum class Step : uint8_t { green, red, yellow, blue, orange, up, down, chord, bar, tilt, review };
struct Check {
  Step step = Step::green;
  unsigned reports = 0;
  bool released = false, motion = false, start = false, power = false, solo = false;
  bool bar = false, tilt = false;
  int bar_rest = 0, bar_peak = 0, tilt_rest = 0, tilt_peak = 0;
  uint64_t last_ms = 0, largest_gap = 0;
  GuitarState state{};
  void sample(const GuitarState& input, uint64_t ms);
  void skip_motion();
  bool playable() const { return step >= Step::bar; }
  Config settings(Method method, uint16_t vid, uint16_t pid) const;
};
const char* instruction(Step step);

struct PanelState {
  const char* heading;
  const char* action;
  const char* detail;
  const char* result;
  const char* commands;
  unsigned stage;
  uint8_t frets;
  int strum;
  int whammy;
  int tilt;
};
void setup(InstallScreen& screen, const Profile& profile);
}  // namespace guitar
}  // namespace gh

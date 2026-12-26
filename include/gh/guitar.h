#pragma once

#include <stddef.h>
#include <stdint.h>

namespace gh {

// The low five bits of each bank are green, red, yellow, blue, orange.
// Axes run from 0 at rest to 255 fully pressed or upright.
struct GuitarState {
  uint8_t frets = 0;
  uint8_t solo_frets = 0;
  uint8_t whammy = 0;
  uint8_t tilt = 0;
  bool up = false;
  bool down = false;
  bool left = false;
  bool right = false;
  bool start = false;
  bool back = false;
  bool p1 = false;
};

// Host-endian fields for a ReXGlue PadState with guitar subtype 6.
struct GuitarPad {
  uint16_t buttons = 0;
  int16_t thumb_rx = -32768;
  int16_t thumb_ry = 0;
};

// Returns nullptr for unknown devices, including ordinary gamepads.
const char* guitar_name(uint16_t vid, uint16_t pid) noexcept;
bool is_ps5_guitar(uint16_t vid, uint16_t pid) noexcept;

// Pass one complete HID input report, including its report ID. On failure
// returns false, clears out, and never reads beyond length.
bool decode_guitar(uint16_t vid, uint16_t pid, const uint8_t* report,
                   size_t length, GuitarState& out) noexcept;

GuitarPad to_xinput(const GuitarState& state) noexcept;

}  // namespace gh

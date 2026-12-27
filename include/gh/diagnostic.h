#pragma once

#include "gh/guitar.h"
#include <functional>

namespace gh {

class Video;
bool fret_test_requested();
enum class SetupAction { retry, fret_test };
SetupAction wait_for_setup_action();
bool import_rc3_requested(int launch_user);
int run_fret_test(Video& video, const std::function<void(const char*)>& log = {});

// All times are milliseconds since this diagnostic started.
struct Diagnostic {
  GuitarState state{};
  const char* name = nullptr;
  const char* status = "";
  unsigned reports = 0;
  unsigned up = 0;
  unsigned down = 0;
  uint64_t up_until = 0;
  uint64_t down_until = 0;
  uint64_t last_report = 0;
  uint64_t idle_exit = 120000;
  uint64_t hold_started = 0;
  uint64_t now = 0;
  bool holding = false;
  bool access_denied = false;

  void sample(uint64_t ms, uint16_t vid, uint16_t pid, const GuitarState& input);
  // Return true when the user has asked to exit or no guitar has been seen
  // for two minutes. The USB status string is borrowed until the next frame.
  bool tick(uint64_t ms, bool connected, bool pad_options, const char* usb_status);

  // Both surfaces are Video::width by Video::height, packed 0xffRRGGBB.
  static void draw_panel(uint32_t* panel);
  void draw(uint32_t* frame, const uint32_t* panel) const;
};

}  // namespace gh

// Exercise the real startup selector with a deterministic pad and clock.
#include "gh/diagnostic.h"
#include "gh/graphics.h"

#include <cassert>
#include <cstdint>
#include <cstdio>

namespace {
uint64_t micros = 0;
uint32_t buttons = 0;
int users = 0, initializations = 0, closes = 0;
int pad_owner = 0;
uint64_t release_at = 0;
uint64_t press_at = 0;
uint32_t next_buttons = 0;
bool plugged = true, already_open = false;
}

extern "C" {
int sceUserServiceInitialize(const void*) { ++users; return 0; }
int sceUserServiceTerminate() { --users; return 0; }
int sceUserServiceGetInitialUser(int* user) { *user = 1; return 0; }
int sceUserServiceGetForegroundUser(int* user) { *user = 1; return 0; }
int scePadInit() { ++initializations; return 0; }
int scePadOpen(int owner, int, int, const void*) {
  pad_owner = owner;
  return plugged && !already_open ? 7 : -1;
}
int scePadGetHandle(int, int, int) { return plugged && already_open ? 8 : -1; }
int scePadClose(int pad) { assert(pad == 7); ++closes; return 0; }
int scePadReadState(int pad, void* sample) {
  assert(pad == 7 || pad == 8);
  auto* words = static_cast<uint32_t*>(sample);
  words[0] = release_at && micros >= release_at ? 0 : buttons;
  if (press_at && micros >= press_at) words[0] = next_buttons;
  words[0x4c / 4] = plugged;
  return 0;
}
uint64_t sceKernelGetProcessTime() { return micros; }
int sceKernelUsleep(unsigned wait) { micros += wait; return 0; }
}

int main() {
  assert(!gh::fret_test_requested());
  assert(micros >= 2300000 && micros < 2320000 && closes == 1 && !users);
  buttons = 0x1000;  // Triangle
  assert(gh::fret_test_requested() && closes == 2);
  already_open = true;
  assert(gh::fret_test_requested() && closes == 2);  // borrowed handle
  buttons |= 0x80000000u;  // PS5 UI owns the input
  assert(!gh::fret_test_requested() && closes == 2);
  plugged = false;
  buttons = 0x1000;
  assert(!gh::fret_test_requested());
  assert(initializations == 1 && !users);
  plugged = true;
  already_open = false;
  buttons = 0x8000;  // Square
  release_at = micros + 500000;
  assert(!gh::import_rc3_requested(42) && pad_owner == 42);
  release_at = 0;
  const auto start = micros;
  assert(gh::import_rc3_requested(42) && micros - start >= 1000000);
  buttons |= 0x80000000u;
  assert(!gh::import_rc3_requested(42));
  plugged = false;
  buttons = 0x8000;
  assert(!gh::import_rc3_requested(42));
  assert(initializations == 1 && !users);
  plugged = true;
  buttons = 0x4000;  // A previously held Cross must not retry in a loop.
  release_at = micros + 500000;
  press_at = micros + 61000000;  // Beyond the old 45-second exit.
  next_buttons = 0x1000;
  assert(gh::wait_for_setup_action() == gh::SetupAction::fret_test && micros >= press_at);
  buttons = 0x80004000;  // Ignore Cross while the PS menu owns the pad.
  release_at = micros + 100000;
  press_at = micros + 250000;
  next_buttons = 0x4000;
  assert(gh::wait_for_setup_action() == gh::SetupAction::retry && micros >= press_at);
  assert(initializations == 1 && !users);
  using M = gh::render::Mode;
  auto never = [](M) { assert(false); };
  press_at = release_at = 0;
  buttons = 0x80000008;
  assert(!gh::choose_graphics(42, M::rhythm, never));
  for (const unsigned direction : {0x10u, 0x20u, 0x40u, 0x80u}) {
    bool right = direction == 0x20 || direction == 0x40;
    unsigned changes = 0;
    buttons = 8;
    press_at = release_at = 0;
    auto choice = gh::choose_graphics(42, M::rhythm, [&](M mode) {
      assert(pad_owner == 42);
      ++changes;
      if (changes == 1) {
        assert(mode == M::rhythm);
        buttons = direction;
      } else {
        assert(changes == 2 && mode == (right ? M::stage : M::original));
        press_at = micros + 400000;  // held D-pad should only move once
        next_buttons = 0x4000;
      }
    });
    assert(changes == 2 && choice == (right ? M::stage : M::original));
  }
  press_at = 0;
  buttons = 8;
  assert(!gh::choose_graphics(42, M::rhythm, [](M) { buttons = 0x2000; }));
  buttons = 8;
  assert(!gh::choose_graphics(42, M::rhythm, [](M) { buttons = 0; }));
  assert(initializations == 1 && !users);
  std::puts("Launch, graphics, retry, Fret Test, save import, intercepted input and disconnected pad passed.");
}

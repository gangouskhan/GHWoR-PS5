// Used by the native setup screen and the gameplay reader. No input hooks,
// USB configuration changes or external service are needed.
#pragma once
#include "gh/registration.h"

#include <array>
#include <algorithm>
#include <utility>

extern "C" {
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int sceUserServiceGetLoginUserIdList(void*);
int sceUserServiceTerminate();
int scePadInit();
int scePadOpen(int, int, int, const void*);
int scePadGetHandle(int, int, int);
int scePadClose(int);
int scePadReadState(int, void*);
int scePadDeviceClassGetExtendedInformation(int, void*);
int scePadDeviceClassParseData(int, const void*, void*);
uint64_t sceKernelGetProcessTime();
int sceKernelUsleep(unsigned);
}

namespace gh::guitar {
constexpr int kStandardPort = 0, kInstrumentPort = 2;
constexpr int kUsers = 4, kPadSources = kUsers * 2;

struct Pad {
  int user = -1, handle = -1, port = kStandardPort;
  bool owned = false, connected = false, intercepted = false, instrument = false;
  int info_rc = -1, pad_class = -1, parse_rc = -1, parsed_class = -1, read_rc = -1;
  uint32_t buttons = 0, edges = 0;
  uint8_t generation = 0;
  uint64_t next_info = 0, sample_time = 0;
  GuitarState sample{};

  Pad() = default;
  Pad(const Pad&) = delete;
  Pad& operator=(const Pad&) = delete;
  ~Pad() { close(); }
  void close() {
    if (handle >= 0 && owned) scePadClose(handle);
    owned = connected = instrument = false;
    handle = user = -1;
    buttons = edges = 0;
    pad_class = parsed_class = -1;
    next_info = 0;
  }

  void open(int id, int kind) {
    if (handle >= 0 && user == id && port == kind) return;
    close();
    port = kind;
    handle = scePadGetHandle(id, kind, 0);
    if (handle < 0) {
      handle = scePadOpen(id, kind, 0, nullptr);
      owned = handle >= 0;
    }
    // During gameplay only the saved port is open here. A special port
    // that resolves to the user's regular pad must not consume that pad.
    if (handle >= 0 && kind == kInstrumentPort && handle == scePadGetHandle(id, kStandardPort, 0)) {
      owned = false;
      close();
      return;
    }
    if (handle >= 0) user = id;
  }

  bool read(uint64_t ms, bool check_class = true) {
    edges = 0;
    sample = {};
    intercepted = false;
    if (handle < 0) return false;
    alignas(16) uint32_t state[64]{};
    read_rc = scePadReadState(handle, state);
    if (read_rc != 0 || !state[0x4c / 4]) {
      connected = false;
      buttons = 0;
      next_info = 0;
      return false;
    }
    sample_time = uint64_t(state[0x50 / 4]) | (uint64_t(state[0x54 / 4]) << 32);
    const auto count = uint8_t(state[0x68 / 4]);
    const bool fresh = !connected || count != generation;
    generation = count;
    connected = true;
    if (state[0] & 0x80000000u) {
      intercepted = true;
      buttons = ~0u;  // Returning from the system menu cannot confirm an option.
      return true;
    }
    edges = fresh ? 0 : state[0] & ~buttons;
    buttons = state[0];
    sample = from_pad(buttons);
    if (!check_class) return true;
    // Use buffers larger than the public layouts. Never interpret extension
    // bytes directly from scePadReadState or treat a pad slot as a model ID.
    const bool probe = fresh || ms >= next_info;
    if (probe) {
      alignas(16) int32_t ext[64]{};
      info_rc = scePadDeviceClassGetExtendedInformation(handle, ext);
      pad_class = info_rc == 0 ? ext[0] : -1;
      next_info = ms + 1000;
    }
    if (probe || instrument || pad_class == 1 || parsed_class == 1) {
      alignas(16) int32_t parsed[64]{};
      parse_rc = scePadDeviceClassParseData(handle, state, parsed);
      parsed_class = parse_rc == 0 ? parsed[0] : -1;
      instrument = parse_rc == 0 &&
          add_instrument(reinterpret_cast<const uint8_t*>(parsed), sizeof(parsed), sample);
    }
    return true;
  }
};

struct Pads {
  std::array<Pad, kPadSources> pad{};
  int service_rc = sceUserServiceInitialize(nullptr);
  int init_rc = scePadInit();
  int users_rc = -1, open_error = 0, read_error = 0;
  int special_error = 0;
  bool tried_special = false;
  uint64_t next_scan = 0;
  ~Pads() {
    for (auto& p : pad) p.close();
    if (service_rc == 0) sceUserServiceTerminate();
  }
  // Fret Test is a preview only. Prefer a verified instrument, otherwise
  // show the controller being played. Ignore the held Triangle used to enter.
  int preview(int previous) const {
    int active = -1;
    for (int i = 0; i < kPadSources; ++i) {
      const auto& p = pad[i];
      if (!p.connected || p.intercepted) continue;
      if (p.instrument) return i;
      if (i == previous && active < 0) active = i;
      const auto edge = from_pad(p.edges);
      if (edge.frets || edge.up || edge.down) active = i;
    }
    return active;
  }
  void update(uint64_t ms, int initial, bool check_class = true) {
    if (init_rc < 0) return;
    if (ms >= next_scan || (check_class && !tried_special)) {
      tried_special |= check_class;
      next_scan = ms + 800;
      std::array<int, kUsers> users{-1,-1,-1,-1};
      users_rc = sceUserServiceGetLoginUserIdList(users.data());
      if (users_rc < 0) users.fill(-1);
      if (initial >= 0 && std::find(users.begin(), users.end(), initial) == users.end()) {
        auto slot = std::find(users.begin(), users.end(), -1);
        if (slot != users.end()) *slot = initial;
      }
      for (auto& p : pad) {
        if (users_rc >= 0 && p.user >= 0 &&
            std::find(users.begin(), users.end(), p.user) == users.end()) p.close();
        if (p.handle >= 0 && p.read_rc < 0) p.close();
      }
      // Each local user can have both a standard pad and a separate
      // instrument. Keep the two independent, even when a port is absent.
      for (const int kind : {kStandardPort, kInstrumentPort}) {
        if (kind == kInstrumentPort && !check_class) continue;
        const auto first = pad.begin() + (kind == kStandardPort ? 0 : kUsers);
        const auto last = first + kUsers;
        for (int id : users) {
          if (id < 0 || std::any_of(first, last, [id](auto& p){ return p.user == id; })) continue;
          const auto slot = std::find_if(first, last, [](auto& p){ return p.handle < 0; });
          if (slot == last) break;
          slot->open(id, kind);
          if (slot->handle < 0) {
            (kind == kStandardPort ? open_error : special_error) = slot->handle;
          } else if (kind == kInstrumentPort &&
                     std::any_of(pad.begin(), first, [&](auto& p){ return p.handle == slot->handle; })) {
            // Some implementations can return the standard handle as an alias.
            slot->owned = false;
            slot->close();
          }
        }
      }
    }
    for (auto& p : pad) {
      if (p.handle >= 0 && !p.read(ms, check_class) && p.read_rc < 0) read_error = p.read_rc;
    }
  }
};
}  // namespace gh::guitar

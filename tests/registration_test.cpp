// Script two PS users and an optional USB receiver. Exercise the production
// wizard, saved settings and transfer to the running input driver.
#include "gh/registration.h"
#include "gh/live_guitar.h"
#include "gh/install_screen.h"
#include "gh/profile.h"
#include "../src/ps5_instrument.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <unistd.h>

#ifdef GH_REGISTERED_TEST
#include "gh/rex_guitar.h"
#include <rex/driver_context.h>
#include <rex/driver_module.h>
#include <rex/hid/input_driver.h>
#endif

extern "C" bool gh_guitar_user(int);
using namespace gh::guitar;
namespace fs = std::filesystem;
namespace {
uint64_t clock_us = 1000000;
int services = 0, open_handles = 0;
constexpr int primary = 123456712, secondary = 123456713, other = 123456714;
enum class Layout { normal, owner_only, swapped, replacement, guest_only };
Layout layout = Layout::normal;
int owner_handle = 20;
enum class Mode { buttons, instrument, special, usb, xbox, cancelled, different, idle, reconnect,
                  dualsense, skip, timeout, p3, p3resume, p3denied, p3short };
Mode mode;
bool p3() {
  return mode == Mode::p3 || mode == Mode::p3resume || mode == Mode::p3denied || mode == Mode::p3short;
}
uint32_t gameplay_buttons = 0;
bool gameplay = false, unplugged = false, overlay = false, pad_as_guitar = false;
bool special_port = false;
bool reviewed = false, offered = false, saved_panel = false;
uint8_t generation = 1;
int ms() { return int(clock_us/1000) - 1000; }
bool between(int a, int b) { return ms() >= a && ms() < b; }
uint32_t action() {
  if (gameplay) return gameplay_buttons;
  if (mode == Mode::reconnect || mode == Mode::idle || mode == Mode::p3resume) return 0;
  if (mode == Mode::dualsense) return 0;
  if (mode == Mode::cancelled || mode == Mode::skip || mode == Mode::timeout) return 0;
  constexpr unsigned sequence[] = {0x4000,0x2000,0x1000,0x8000,0x400,0x10,0x40,0x6040};
  if (between(400,1200) && ms()%100 < 55) return sequence[(ms()-400)/100];
  if (between(1650,1710)) return 8;
  if (between(1780,1820)) return 4;
  return 0;
}
uint32_t owner_buttons() {
  if (gameplay) return 0;
  if (mode == Mode::idle || mode == Mode::reconnect || mode == Mode::p3resume) return 0;
  if (mode == Mode::dualsense) return between(100,180) ? 0x2000 : 0;
  if (mode == Mode::skip) return between(100,180) ? 0x4000 : 0;
  if (between(100,200)) return 0x1000;
  if (mode == Mode::different && between(500,560)) return 0x2000;
  if ((mode == Mode::cancelled || mode == Mode::different ||
       mode == Mode::p3denied || mode == Mode::p3short) && ms() >= 1950) return 8;
  if (between(2000,2150)) return 0x4000;
  return 0;
}
uint8_t bar() { return between(1250,1350) ? 240 : 8; }
uint8_t tilt() { return between(1450,1550) ? 168 : 10; }
std::string file(const char* name) {
  std::ifstream f(name);
  return {std::istreambuf_iterator<char>(f), {}};
}
}  // namespace

extern "C" {
int sceUserServiceInitialize(const void*) { ++services; return 0; }
int sceUserServiceTerminate() { --services; return 0; }
int sceUserServiceGetLoginUserIdList(void* data) {
  auto* u = static_cast<int*>(data);
  u[0] = primary;
  if (layout != Layout::owner_only) u[1] = layout == Layout::replacement ? other : secondary;
  if (layout == Layout::swapped) std::swap(u[0], u[1]);
  return 0;
}
int scePadInit() { return 0; }
int scePadGetHandle(int id, int type, int) {
  if (type == 2) return mode == Mode::different && id == primary ? 20 : -1;
  assert(type == 0);
  return id == primary ? owner_handle : -1;
}
int scePadOpen(int id, int type, int, const void*) {
  if (type == 2) {
    if (!special_port || id != primary) return -29;
    ++open_handles;
    return 22;
  }
  assert(type == 0);
  assert(id == secondary || id == other);
  ++open_handles;
  return 21;
}
int scePadClose(int handle) {
  assert((handle == 21 || handle == 22) && open_handles);
  --open_handles;
  return 0;
}
int scePadReadState(int handle, void* raw) {
  auto* d = static_cast<uint32_t*>(raw);
  const bool single = layout == Layout::owner_only;
  const bool guitar = handle == (special_port ? 22 : single ? owner_handle : 21);
  d[0x4c/4] = (guitar && unplugged) || (handle == 20 && (owner_handle != 20 ||
                layout == Layout::guest_only)) ? 0 : 1;
  d[0x68/4] = generation;
  d[0x50/4] = uint32_t(clock_us);
  d[0] = handle == owner_handle ? owner_buttons() : 0;
  if (guitar && mode != Mode::xbox && !p3()) d[0] |= action();
  if (handle == 21 && mode == Mode::different && between(500,560)) d[0] = 0;
  if (guitar && overlay) d[0] |= 0x80000000u;
  return 0;
}
int scePadDeviceClassGetExtendedInformation(int h, void* raw) {
  static_cast<int*>(raw)[0] = h == (special_port ? 22 : 21) && pad_as_guitar;
  return 0;
}
int scePadDeviceClassParseData(int h, const void* raw, void* info) {
  if (layout == Layout::owner_only) return 0;  // class 0, valid_guitar=0
  if (h != (special_port ? 22 : 21) || !pad_as_guitar) return -1;
  auto* d = static_cast<uint8_t*>(info);
  d[0] = d[4] = 1;
  d[9] = bar(); d[10] = tilt();
  d[11] = from_pad(*static_cast<const uint32_t*>(raw)).frets;
  return 0;
}
uint64_t sceKernelGetProcessTime() { return clock_us; }
int sceKernelUsleep(unsigned delta) {
  clock_us += delta;
  assert(ms() < 130000);
  return 0;
}
}

namespace gh {
int Video::open() noexcept {
  static uint32_t canvas;
  canvas_ = &canvas;
  return 0;
}
void Video::close() noexcept { canvas_ = nullptr; }
bool InstallScreen::open() { return video_.open() == 0; }
void InstallScreen::instrument(const PanelState& view) {
  offered |= !std::strcmp(view.heading, "Player controls") && std::strstr(view.commands, "Register");
  reviewed |= std::strstr(view.action, "Review") != nullptr;
  saved_panel |= std::strstr(view.action, "saved") != nullptr;
}
UsbGuitar::~UsbGuitar() = default;
UsbRoute UsbGuitar::route() const noexcept { return UsbRoute::fs; }
bool UsbGuitar::poll(UsbReport& out, std::span<const uint16_t> claimed) noexcept {
  out = {};
  if (layout == Layout::owner_only) {
    std::strcpy(status_, "No supported USB guitar");
    return false;
  }
  const bool xbox = mode == Mode::xbox;
  detected_vid_ = p3() ? 0x12ba : xbox ? 0x1430 : 0x0e6f;
  detected_pid_ = p3() ? 0x0100 : xbox ? 0x4748 : 0x0249;
  detected_location_ = 0x102;
  if (mode == Mode::p3short) {
    rejected_length_ = 26;
    return false;
  }
  if (mode != Mode::usb && !xbox && (!p3() || mode == Mode::p3denied)) {
    if (hints_enabled_ && !hint_count_ && mode == Mode::cancelled)
      hints_[hint_count_++] = {0x0e6f, 0xfedc, 64, 3, 0x81};
    access_denied_ = true;
    if (mode == Mode::timeout)
      std::snprintf(status_, sizeof(status_), "flapping reader %d", ms() / 100);
    else std::strcpy(status_, "input unavailable (13)");
    std::strcpy(details_, "direct=13 usb_fs=open(1) usbd=load(error)");
    return false;
  }
  if (yield_reader_) { yield_reader_ = false; return false; }
  if (!location_) for (auto occupied : claimed) if (occupied == detected_location_) return false;
  location_ = detected_location_;
  connected_ = yield_reader_ = true;
  out.vid = detected_vid_; out.pid = detected_pid_;
  auto a = from_pad(action());
  if (p3()) {
    out.size = 27;
    out.data[0] = ((a.frets & 3) << 1) | ((a.frets & 4) >> 2) | (a.frets & 24);
    out.data[1] = (a.start ? 0x0a : 0) | (a.p1 ? 1 : 0);
    out.data[2] = a.up ? 0 : a.down ? 4 : 8;
    out.data[5] = bar() == 240 ? 255 : 128;
    const int x = tilt() > 100 ? 380 : 500;
    if (x == 380) out.data[0] |= 0x20;
    out.data[19] = x & 255;
    out.data[20] = x >> 8;
  } else if (xbox) {
    out.size = 20; out.data[1] = 20;
    const auto buttons = to_xinput(a).buttons;
    out.data[2] = buttons & 255; out.data[3] = buttons >> 8;
    out.data[11] = bar() == 240 ? 0x7f : 0x80;
    out.data[13] = tilt() > 100 ? 0x70 : 0;
  } else {
    out.size = 64; out.data[0] = 1;
    out.data[8] = a.up ? 0 : a.down ? 4 : 15;
    out.data[41] = bar(); out.data[42] = tilt();
    out.data[43] = a.frets;
  }
  return true;
}
}  // namespace gh

#ifdef GH_REGISTERED_TEST
struct Context final : rex::IDriverContext {
  rex::ISettingsRegistry& GetSettingsRegistry() override { std::abort(); }
  rex::ILogger& GetLogger() override { std::abort(); }
  rex::Result<void> RunOnUIThread(rex::MoveOnlyFunction<void()>) override { std::abort(); }
  void PostToUIThread(rex::MoveOnlyFunction<void()>) override { std::abort(); }
};
void run_driver() {
  using namespace rex::hid;
  auto module = gh::guitar_module();
  constexpr auto key = rex::IDriverModule::kInterface;
  auto* provider = static_cast<rex::IDriverModule*>(module->QueryInterface(key.name, key.version));
  auto instance = provider->GetDrivers().front().create();
  auto& driver = static_cast<IInputDriver&>(*instance);
  Context context;
  assert(driver.Initialize(context));
  std::vector<PadDevice> devices;
  driver.EnumerateDevices(devices);
  assert(devices.size() == 1);
  if (p3()) assert(devices.front().info.type == PadType::kPS3);
  auto id = devices.front().id;
  auto caps = driver.GetDeviceCapabilities(id);
  assert(caps && caps->subtype == (mode == Mode::xbox ? 7 : 6));
  auto state = driver.GetDeviceState(id);
  const auto expected = gameplay_buttons == 0x6040 ? kPadA | kPadB | kPadDPadDown :
                                                    kPadA | kPadLeftShoulder | kPadDPadDown;
  assert(state && state->buttons == expected);
  driver.Shutdown();
}
#endif

void run(gh::Profile profile, Mode scenario, bool special, bool expect_owner = false) {
  assert(!services && !open_handles && !gh_guitar_user(primary) && !gh_guitar_user(secondary));
  clock_us = 1000000;
  gameplay = offered = reviewed = saved_panel = false;
  pad_as_guitar = special;
  if (scenario != Mode::reconnect && scenario != Mode::idle)
    special_port = scenario == Mode::special;
  mode = scenario;
  gh::InstallScreen screen;
  assert(screen.open());
  setup(screen, profile);
  assert(offered);
  assert(gh_guitar_user(primary) == expect_owner);
  gameplay = true;
}

int main() {
  namespace inst = gh::guitar;
  auto cwd = fs::current_path();
  char temp[] = "/tmp/gh-input-test-XXXXXX";
  assert(mkdtemp(temp));
  fs::current_path(temp);
  fs::create_directory("settings");
  gh::Profile p{primary, "PrivateName", "settings"};
  run(p, Mode::skip, false);
  assert(!registered_pad() && !registered_usb() && !reviewed && !services);
  assert(load(p.root).method == Method::none);
  for (auto m : {Mode::buttons, Mode::instrument, Mode::special, Mode::usb, Mode::p3, Mode::xbox}) {
    run(p, m, m == Mode::instrument || m == Mode::special);
    assert(reviewed && saved_panel);
    auto config = load(p.root);
    const Method method = m == Mode::buttons ? Method::buttons :
                          (m == Mode::instrument || m == Mode::special) ? Method::instrument : Method::fs;
    assert(config.method == method && config.bar == (m != Mode::buttons) && config.tilt == config.bar);
    assert(gh_guitar_user(secondary) == (m != Mode::xbox && m != Mode::special && m != Mode::p3));
    assert(registered_pad() == config.native());
    assert(bool(registered_usb()) != registered_pad());
    if (config.native()) {
      gh::GuitarState sample;
      gameplay_buttons = 0x4440;
      assert(read_pad(sample) && !sample.down && !sample.frets);
      gameplay_buttons = 0;
      assert(read_pad(sample));
      gameplay_buttons = 0x4440;
      assert(read_pad(sample) && sample.down && sample.frets == 17);
      assert(!sample.whammy && !sample.tilt);
      overlay = true;
      assert(read_pad(sample) && !sample.frets && !sample.down);
      overlay = false;
      unplugged = true;
      assert(!read_pad(sample));
      unplugged = false;
      gameplay_buttons = 0x1000;
      assert(read_pad(sample) && !sample.frets);
      gameplay_buttons = 0;
      assert(read_pad(sample));
      gameplay_buttons = 0x2010;
      assert(read_pad(sample) && sample.frets == 2 && sample.up);
    }
    gameplay_buttons = 0x4440;
#ifdef GH_REGISTERED_TEST
    run_driver();
#else
    release();
#endif
    auto log = file("guitar-registration.log");
    assert(log.find("selected source=") != std::string::npos);
    assert(log.find("usb_poll_mean_us=") != std::string::npos);
    assert(log.find("observed_mean_gap_us=") != std::string::npos);
    assert(log.find("frets_seen=GRYBO solo_seen=----- strum_up=1 strum_down=1") != std::string::npos);
    assert(log.find("PrivateName") == std::string::npos && log.find("12345671") == std::string::npos);
    if (m == Mode::p3) {
      assert(config.vid == 0x12ba && config.pid == 0x0100);
      assert(log.find("P3 12ba:0100 detected expected_bytes=27") != std::string::npos);
      assert(log.find("P3 whammy_raw=128..255 accel_x=380..500 tilt_flag=1 "
                      "start_seen=1 select_seen=1 other_menu_bits=8") != std::string::npos);
#ifdef GH_REGISTERED_TEST
      assert(log.find("gameplay USB receiving") != std::string::npos);
#endif
      run(p, Mode::p3resume, false);
      assert(registered_usb() && !reviewed && !saved_panel);
      assert(log == file("guitar-registration.log"));
      assert(file("guitar-reconnect.log").find("saved reader confirmed") != std::string::npos);
      release();
    } else assert(log.find("P3 12ba:0100") == std::string::npos);
    if (m == Mode::special) {
      assert(log.find("source=4 port=2") != std::string::npos);
      assert(log.find("selected source=4 method=PS5 guitar") != std::string::npos);
    }
    if (config.native()) {
      assert(log.find("direct=13") != std::string::npos);
      assert(log.find("gameplay pad receiving") != std::string::npos);
      run(p, Mode::idle, false);
      assert(registered_pad() == (m == Mode::buttons) && gh_guitar_user(secondary) == registered_pad());
      release();
      if (m == Mode::buttons) {
        assert(config.button_user == secondary && !config.special_port);
        run(p, Mode::reconnect, true);
        assert(registered_pad() && gh_guitar_user(secondary));
        unplugged = true;
        gh::GuitarState input;
        assert(!read_pad(input));
        unplugged = pad_as_guitar = false;
        gameplay_buttons = 0;
        assert(read_pad(input));
        gameplay_buttons = 0x8040;
        assert(read_pad(input) && input.frets == 8 && input.down);
        release();
        layout = Layout::replacement;
        run(p, Mode::idle, false);
        assert(!registered_pad() && !gh_guitar_user(other));
        layout = Layout::swapped;
      }
      run(p, Mode::reconnect, m == Mode::instrument || m == Mode::special);
      assert(registered_pad() && !reviewed && !saved_panel);
      assert(gh_guitar_user(secondary) == (m != Mode::special));
      if (m != Mode::buttons) {
        // A verified instrument alone cannot opt in to ordinary pads.
        gh::GuitarState input;
        unplugged = true;
        assert(!read_pad(input));
        unplugged = pad_as_guitar = false;
        gameplay_buttons = 0;
        assert(!read_pad(input));
      }
      assert(log == file("guitar-registration.log"));
      release();
      layout = Layout::normal;
    }
    assert(!services && !open_handles);
  }
  // Automatic recovery must identify the actual reader, keep calibration
  // in the profile and never replace the preference without a save press.
  const auto original = load(p.root);
  const Config saved_service{Method::usbd, 0x12ba, 0x0100, 8, 240, 10, true, true, true};
  assert(save(p.root, saved_service));
  const auto service_file = file("settings/guitar.cfg");
  run(p, Mode::p3resume, false);
  assert(registered_usb() && !registered_pad() && !saved_panel);
  assert(file("guitar-reconnect.log").find("reader fallback preferred=USBD selected=USB FS") != std::string::npos);
  assert(file("settings/guitar.cfg") == service_file);
  release();
  // A different receiver must not inherit USB settings or calibration.
  run(p, Mode::reconnect, true);
  assert(!registered_pad() && !registered_usb() && !gh_guitar_user(secondary));
  release();
  assert(save(p.root, {Method::fs, 0x0e6f, 0x0249}));
  run(p, Mode::reconnect, false);
  assert(!registered_pad() && !registered_usb() && !gh_guitar_user(secondary));
  release();
  run(p, Mode::reconnect, true);
  assert(registered_pad() && !registered_usb() && gh_guitar_user(secondary));
  assert(paired_receiver() == 0x102 && load(p.root).method == Method::fs);
  assert(file("guitar-reconnect.log").find("preferred=USB FS selected=PS5 guitar") != std::string::npos);
  release();
  assert(save(p.root, {Method::instrument}));
  run(p, Mode::p3resume, false);
  assert(registered_usb() && !registered_pad() && load(p.root).method == Method::instrument);
  assert(file("guitar-reconnect.log").find("preferred=PS5 guitar selected=USB FS") != std::string::npos);
  release();
  assert(save(p.root, {Method::buttons}));
  run(p, Mode::p3resume, false);
  assert(!registered_usb() && !registered_pad());
  release();
  // Issue #3. An existing v1.1.1 registration, a single standard pad
  // (class 0, parse_rc 0) and no supported USB device. Launch with no input.
  const auto legacy = file("settings/guitar.cfg");
  assert(legacy.size() == 15 && legacy.substr(0, 4) == "GHG\1");
  run(p, Mode::idle, false);
  assert(!registered_pad());  // No way to identify one of two ordinary pads.
  layout = Layout::guest_only;
  run(p, Mode::idle, false);
  assert(!registered_pad());  // Never take a different user's pad on a guess.
  layout = Layout::owner_only;
  run(p, Mode::idle, false, true);
  assert(registered_pad() && !registered_usb() && ms() == 4000 && !reviewed && !saved_panel);
  assert(file("settings/guitar.cfg") == legacy);
  auto reconnect = file("guitar-reconnect.log");
  assert(reconnect.find("USB 0000:0000 No supported USB guitar") != std::string::npos);
  assert(reconnect.find("auto restore=single legacy pad") != std::string::npos);
  assert(reconnect.find("selected source=0 method=PS5 buttons") != std::string::npos);
  gh::GuitarState sample;
  gameplay_buttons = 0;
  assert(read_pad(sample));
  gameplay_buttons = 0x6040;  // Ordinary green + red chord and a real strum.
  assert(read_pad(sample) && sample.frets == 3 && sample.down);
  owner_handle = 23;  // Old handle still returns success with connected=0.
  assert(!read_pad(sample) && !sample.frets && !sample.down);
  clock_us += 1000000;
  assert(read_pad(sample) && !sample.frets && !sample.down);
  gameplay_buttons = 0;
  assert(read_pad(sample));
  ++generation;  // A replacement pad can also reuse a handle.
  assert(!read_pad(sample));
  assert(read_pad(sample));
  gameplay_buttons = 0x6040;
#ifdef GH_REGISTERED_TEST
  run_driver();  // One guitar, subtype 6, chord and strum preserved in ReXGlue.
#else
  assert(read_pad(sample) && sample.frets == 3 && sample.down);
  release();
#endif
  owner_handle = 20;
  run(p, Mode::dualsense, false);
  assert(!registered_pad() && !registered_usb() && ms() < 200);
  assert(file("settings/guitar.cfg") == legacy);
  assert(file("guitar-reconnect.log").find("DualSense selected") != std::string::npos);
  run(p, Mode::buttons, false, true);
  assert(reviewed && saved_panel && load(p.root).button_user == primary);
  release();
  const auto bound = file("settings/guitar.cfg");
  assert(bound.size() == 20 && bound.substr(0, 4) == "GHG\2");
  // A paired wireless controller can wake after the controls screen.
  // Only a previously assigned player and port may remain pending.
  unplugged = true;
  run(p, Mode::idle, false, true);
  assert(registered_pad() && !read_pad(sample));
  assert(file("guitar-reconnect.log").find("waiting for saved PS5 buttons") != std::string::npos);
  unplugged = false;
  gameplay_buttons = 0;
  assert(read_pad(sample));
  gameplay_buttons = 0x4010;
  assert(read_pad(sample) && sample.frets == 1 && sample.up);
  assert(file("guitar-reconnect.log").find("gameplay pad reconnected method=PS5 buttons") != std::string::npos);
  release();
  overlay = true;
  run(p, Mode::idle, false, true);
  assert(read_pad(sample) && !sample.frets && !sample.up);
  overlay = false;
  assert(read_pad(sample) && !sample.frets && !sample.up);
  gameplay_buttons = 0;
  assert(read_pad(sample));
  release();
  layout = Layout::swapped;
  run(p, Mode::idle, false, true);
  assert(registered_pad() && !gh_guitar_user(secondary));
  reconnect = file("guitar-reconnect.log");
  assert(reconnect.find("auto restore=saved player") != std::string::npos);
  assert(reconnect.find("selected source=1 method=PS5 buttons") != std::string::npos);
  assert(reconnect.find("12345671") == std::string::npos);
  release();
  layout = Layout::normal;
  run(p, Mode::special, false);
  assert(registered_pad() && load(p.root).special_port && !gh_guitar_user(secondary));
  release();
  run(p, Mode::idle, false);
  assert(registered_pad() && !gh_guitar_user(secondary));
  release();
  special_port = false;
  run(p, Mode::idle, false);
  assert(!registered_pad());  // A standard pad cannot replace the special port.
  for (auto bad : {bound.substr(0, 15), bound + "x", bound.substr(0, 15) + std::string(5, '\0'),
                   bound.substr(0, 19) + "\2", bound.substr(0, 4) + "\5" + bound.substr(5)}) {
    std::ofstream("settings/guitar.cfg", std::ios::binary) << bad;
    assert(load(p.root).method == Method::none);
  }
  layout = Layout::owner_only;
  run(p, Mode::idle, false);
  assert(!registered_pad() && !registered_usb());
  layout = Layout::normal;
  {
    Pads pads;
    auto& a = pads.pad[0];
    auto& b = pads.pad[1];
    a.connected = b.connected = true;
    a.buttons = 0x1000;  // Triangle held when Fret Test opens.
    assert(pads.preview(-1) == -1);
    b.edges = 0x40;
    assert(pads.preview(-1) == 1);
    b.edges = 0;
    assert(pads.preview(1) == 1);
    a.edges = 0x4000;
    assert(pads.preview(1) == 0);
    b.instrument = true;
    assert(pads.preview(0) == 1);
    b.intercepted = true;
    assert(pads.preview(1) == 0);
  }
  assert(save(p.root, original));
  const auto existing = file("settings/guitar.cfg");
  for (auto m : {Mode::p3denied, Mode::p3short}) {
    run(p, m, false);
    assert(!registered_usb() && !reviewed && !saved_panel && file("settings/guitar.cfg") == existing);
    const auto log = file("guitar-registration.log");
    assert(log.find("P3 12ba:0100 valid_reports=0") != std::string::npos);
    assert(log.find(m == Mode::p3denied ? "direct=13" : "P3 rejected_bytes=26") != std::string::npos);
    assert(log.find("whammy_raw=") == std::string::npos);
  }
  run(p, Mode::different, false);
  assert(!saved_panel && !reviewed && file("settings/guitar.cfg") == existing);
  assert(file("guitar-registration.log").find("cancelled") != std::string::npos);
  assert(file("guitar-registration.log").find("other_frets_at_step=--YBO") != std::string::npos);
  assert(!file("guitar-registration-previous.log").empty());
  assert(!gh_guitar_user(secondary));
  run(p, Mode::cancelled, true);
  assert(!reviewed && !services);
  const auto cancelled = file("guitar-registration.log");
  assert(cancelled.find("unrecognised HID 0e6f:fedc if=3 ep=81 capacity=64 input=unopened") != std::string::npos);
  assert(cancelled.find("unrecognised HID") == cancelled.rfind("unrecognised HID"));
  run(p, Mode::timeout, false);
  const auto timeout = file("guitar-registration.log");
  assert(timeout.find("source=1 step=Press green frets_seen=-----") != std::string::npos);
  assert(timeout.find("timeout, previous settings retained") != std::string::npos);
  assert(std::count(timeout.begin(), timeout.end(), '\n') <= 112);
  assert(!reviewed && !services && !open_handles && file("settings/guitar.cfg") == existing);
  std::ofstream("settings/guitar.cfg", std::ios::binary | std::ios::app) << "junk";
  assert(load(p.root).method == Method::none);
  fs::current_path(cwd);
  fs::remove_all(temp);
  puts("Registration, player isolation, profile persistence and gameplay handoff passed");
}

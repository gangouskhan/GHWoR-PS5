// Link the real ReXGlue guitar provider and HID decoder against a scripted
// transport. Omit usb_ps5.cpp when building this test.
#include "gh/rex_guitar.h"
#include "gh/usb.h"

#include <rex/driver_context.h>
#include <rex/driver_module.h>
#include <rex/hid/input_driver.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <mutex>
#include <thread>

namespace {
using namespace std::chrono_literals;
using namespace rex::hid;

void check(bool ok, int line) {
  if (ok) return;
  std::fprintf(stderr, "ReXGlue guitar test failed at line %d\n", line);
  std::exit(EXIT_FAILURE);
}

#define CHECK(expr) check(static_cast<bool>(expr), __LINE__)

class Context final : public rex::IDriverContext {
 public:
  rex::ISettingsRegistry& GetSettingsRegistry() override { std::abort(); }
  rex::ILogger& GetLogger() override { std::abort(); }
  rex::Result<void> RunOnUIThread(rex::MoveOnlyFunction<void()>) override { std::abort(); }
  void PostToUIThread(rex::MoveOnlyFunction<void()>) override { std::abort(); }
};

std::array<std::deque<gh::UsbReport>, 4> queues;
std::mutex events_mutex;

void push(gh::UsbReport event, size_t receiver = 0) {
  std::lock_guard lock(events_mutex);
  queues[receiver].push_back(event);
}

gh::UsbReport riffmaster(uint8_t frets, uint8_t hat) {
  gh::UsbReport report;
  report.vid = 0x0e6f;
  report.pid = 0x0249;
  report.size = 64;
  report.data[0] = 1;
  report.data[8] = hat;
  report.data[43] = frets;
  return report;
}

template <typename Predicate>
void wait_for(Predicate ready) {
  const auto deadline = std::chrono::steady_clock::now() + 2s;
  while (!ready()) {
    CHECK(std::chrono::steady_clock::now() < deadline);
    std::this_thread::sleep_for(1ms);
  }
}
}  // namespace

namespace gh {
UsbGuitar::~UsbGuitar() = default;

bool UsbGuitar::poll(UsbReport& out, std::span<const uint16_t> claimed) noexcept {
  std::lock_guard lock(events_mutex);
  if (!location_) {
    for (uint16_t i = 1; i <= queues.size(); ++i) {
      if (!queues[i - 1].empty() && std::find(claimed.begin(), claimed.end(), i) == claimed.end()) {
        location_ = i;
        break;
      }
    }
  }
  if (!location_) return false;
  auto& events = queues[location_ - 1];
  if (events.empty()) return false;
  out = events.front();
  events.pop_front();
  connected_ = out.size != 0;
  if (!connected_) location_ = 0;
  return connected_;
}
}  // namespace gh

int main() {
  auto* module = gh::guitar_module();
  CHECK(module == gh::guitar_module());
  CHECK(module->GetName() == "rexhid-guitar");
  const auto& key = rex::IDriverModule::kInterface;
  CHECK(module->QueryInterface(key.name, key.version + 1) == nullptr);
  auto* provider = static_cast<rex::IDriverModule*>(module->QueryInterface(key.name, key.version));
  CHECK(provider && provider->GetDrivers().size() == 1);
  const auto& registration = provider->GetDrivers().front();
  CHECK(registration.name == "guitar" && registration.type == rex::DriverType::kInput);
  auto instance = registration.create();
  auto& driver = static_cast<IInputDriver&>(*instance);
  CHECK(driver.GetName() == registration.name);

  Context context;
  std::vector<PadDevice> devices;
  // Short down-up strums between game reads. Keep the latest direction only
  // as a level, both as press events, and never mistake solo orange for LB+L3.
  push(riffmaster(0, 15));
  push(riffmaster(1, 4));
  push(riffmaster(1, 15));
  push(riffmaster(1, 0));
  auto last = riffmaster(1, 15);
  last.data[41] = 255;
  last.data[42] = 167;
  last.data[44] = 16;
  push(last);
  const auto before = std::chrono::steady_clock::now();
  CHECK(driver.Initialize(context));
  const auto initial_revision = driver.GetDeviceRevision();
  CHECK(initial_revision != 0);
  driver.EnumerateDevices(devices);
  CHECK(devices.size() == 1);
  const auto id = devices[0].id;
  CHECK(devices[0].info.type == PadType::kPS5 && devices[0].identity.product == 0x0249);
  CHECK(devices[0].whammy_rests && devices[0].whammy_bar);
  auto state = driver.GetDeviceState(id);
  CHECK(state && state->thumb_rx == 32767 && state->thumb_ry == 32767);
  CHECK((state->buttons & kPadDPadDown) == 0);
  // A heavily loaded test host may have already passed the minimum duration.
  if (std::chrono::steady_clock::now() - before < 17ms) CHECK(state->buttons & kPadDPadUp);
  CHECK(driver.TakeDevicePresses(id) == (kPadA | kPadLeftShoulder | kPadDPadUp | kPadDPadDown));
  CHECK(driver.TakeDevicePresses(id) == 0);
  auto caps = driver.GetDeviceCapabilities(id);
  CHECK(caps && caps->subtype == 6 && caps->supported.buttons == 0xf13f);
  CHECK(driver.SetDeviceVibration(id, {}));
  wait_for([&] {
    auto current = driver.GetDeviceState(id);
    return current && current->buttons == (kPadA | kPadLeftShoulder);
  });

  push(riffmaster(3, 15));
  wait_for([&] { return driver.TakeDevicePresses(id) == kPadB; });
  CHECK(driver.GetDeviceRevision() == initial_revision);
  push({});  // Hot-unplug while holding frets.
  wait_for([&] { return driver.GetDeviceRevision() != initial_revision; });
  driver.EnumerateDevices(devices);
  CHECK(devices.empty() && driver.TakeDevicePresses(id) == 0);
  const auto missing = driver.GetDeviceState(id);
  CHECK(!missing && missing.error().category == rex::ErrorCategory::kNotFound);
  CHECK(!driver.GetDeviceCapabilities(id) && !driver.SetDeviceVibration(id, {}));

  const auto disconnected_revision = driver.GetDeviceRevision();
  push(riffmaster(0, 15));
  wait_for([&] { return driver.GetDeviceRevision() != disconnected_revision; });
  driver.EnumerateDevices(devices);
  CHECK(devices.size() == 1 && devices[0].id != id && !driver.GetDeviceState(id));
  state = driver.GetDeviceState(devices[0].id);
  CHECK(state && state->buttons == 0 && state->thumb_rx == -32768 && state->thumb_ry == 0);
  CHECK(driver.TakeDevicePresses(devices[0].id) == 0);
  driver.Shutdown();
  driver.EnumerateDevices(devices);
  CHECK(devices.empty());
  // Same VID/PID on four different USB addresses. The two strum
  // directions, button edges, releases and revisions are per receiver.
  for (int i = 0; i < 4; ++i) push(riffmaster(1u << i, i & 1 ? 0 : 4), i);
  CHECK(driver.Initialize(context));
  driver.EnumerateDevices(devices);
  CHECK(devices.size() == 4);
  const uint16_t buttons[4] = {kPadA | kPadDPadDown, kPadB | kPadDPadUp,
                               kPadY | kPadDPadDown, kPadX | kPadDPadUp};
  for (size_t i = 0; i < 4; ++i) {
    auto pad = driver.GetDeviceState(devices[i].id);
    CHECK(pad && pad->buttons == buttons[i]);
    CHECK(driver.TakeDevicePresses(devices[i].id) == buttons[i]);
  }
  const auto first = devices.front().id;
  const auto second = devices[1].id;
  push({}, 0);
  wait_for([&] { return !driver.GetDeviceState(first); });
  driver.EnumerateDevices(devices);
  CHECK(devices.size() == 3 && devices[0].id == second);
  auto unaffected = driver.GetDeviceState(second);
  CHECK(unaffected && unaffected->buttons == buttons[1]);
  CHECK(driver.TakeDevicePresses(second) == 0);
  push(riffmaster(16, 15), 0);
  wait_for([&] { driver.EnumerateDevices(devices); return devices.size() == 4; });
  CHECK(devices[0].id != first && devices[1].id == second);
  CHECK(driver.TakeDevicePresses(devices[0].id) == kPadLeftShoulder);
  driver.Shutdown();

  // Mix XUSB and HID on different ports. A physical guitar retains its
  // full signed axes and actual strum control when playing beside another.
  gh::UsbReport xplorer{0x1430, 0x4748,
                        {0, 20, 2, 0xb0, 65, 141, 0, 0, 0, 0, 0x34, 0x12, 0xc6, 0xfa}, 20};
  push(xplorer);
  push(riffmaster(8, 0), 1);
  CHECK(driver.Initialize(context));
  driver.EnumerateDevices(devices);
  CHECK(devices.size() == 2 && devices[0].info.type == PadType::kX360);
  CHECK(devices[0].identity.vendor == 0x1430 && devices[0].identity.product == 0x4748);
  CHECK(devices[0].whammy_bar && devices[0].whammy_rests);
  const auto wired = devices[0].id, receiver = devices[1].id;
  auto wired_caps = driver.GetDeviceCapabilities(wired);
  CHECK(wired_caps && wired_caps->subtype == 7 && wired_caps->supported.buttons == 0xf13f);
  auto chord = driver.GetDeviceState(wired);
  CHECK(chord && chord->buttons == 0xb002 && chord->thumb_rx == 0x1234 && chord->thumb_ry == -1338);
  CHECK(driver.TakeDevicePresses(wired) == 0xb002);
  CHECK(driver.TakeDevicePresses(receiver) == (kPadX | kPadDPadUp));
  push({});
  wait_for([&] { return !driver.GetDeviceState(wired); });
  CHECK(driver.GetDeviceState(receiver) && !driver.TakeDevicePresses(wired));
  xplorer.data[2] = xplorer.data[3] = xplorer.data[10] = 0;
  xplorer.data[11] = 128;
  push(xplorer);
  wait_for([&] { driver.EnumerateDevices(devices); return devices.size() == 2; });
  CHECK(devices[0].id != wired && devices[1].id == receiver);
  state = driver.GetDeviceState(devices[0].id);
  CHECK(state && !state->buttons && state->thumb_rx == -32768);
  driver.Shutdown();
  std::puts("ReXGlue guitar provider and hotplug tests passed.");
}

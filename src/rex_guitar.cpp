#include "gh/version.h"
#include "gh/rex_guitar.h"

#include "gh/guitar.h"
#include "gh/usb.h"
#include "gh/live_guitar.h"

#include <rex/driver_module.h>
#include <rex/hid/input_driver.h>
#if REX_PLATFORM_PROSPERO
#include <rex/logging/log_category.h>
#endif

#include <array>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <memory>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

namespace gh {
namespace {

using namespace std::chrono_literals;
using namespace rex::hid;
using rex::ErrorCategory;
using rex::Result;
using Clock = std::chrono::steady_clock;

// XInput polls levels. A press and release can both fit between two 60 Hz
// reads. Match GHWoR's 17 ms minimum press and also keep independent edges
// for the SDK's TakeDevicePresses. Opposite directions replace each other.
struct Reading {
  GuitarPad pad;
  uint16_t presses = 0;
  std::array<Clock::time_point, 16> hold_until{};

  void update(GuitarPad sample) {
    const auto now = Clock::now();
    const auto down = static_cast<uint16_t>(sample.buttons & ~pad.buttons);
    presses |= down;
    for (unsigned i = 0; i < hold_until.size(); ++i) {
      if (!(down & (1u << i))) continue;
      hold_until[i] = now + 17ms;
      // The four low bits are up/down and left/right, in that order.
      if (i < 4) hold_until[i ^ 1] = {};
    }
    pad = sample;
  }

  PadState current() const {
    PadState state;
    state.buttons = pad.buttons;
    state.thumb_rx = pad.thumb_rx;
    state.thumb_ry = pad.thumb_ry;
    const auto now = Clock::now();
    for (unsigned i = 0; i < hold_until.size(); ++i) {
      if (now < hold_until[i]) state.buttons |= static_cast<uint16_t>(1u << i);
    }
    return state;
  }
};

class GuitarDriver final : public IInputDriver {
 public:
  ~GuitarDriver() override { Shutdown(); }

  std::string_view GetName() const override { return "guitar"; }

  Result<void> Initialize(rex::IDriverContext&) override {
    if (worker_.joinable()) return rex::Ok();
#if REX_PLATFORM_PROSPERO
    REXHID_INFO("[PS5 build] " GHWOR_PS5_VERSION " guitar input");
#endif
    // Prime enumeration before ReXGlue assigns user slots. All subsequent
    // scanning and nonblocking USB reads stay off the game's input lock.
    auto readers = std::make_unique<Receivers>();
    poll_all(*readers);
    // A nonblocking endpoint often opens between reports. Let already
    // paired receivers send their first sample before user slots are set.
    const auto deadline = Clock::now() + 24ms;
    while (Clock::now() < deadline) {
      bool pending = false;
      for (size_t i = 0; i < kPlayers; ++i) {
        auto& reader = readers->reader(i);
        pending |= reader.location() && !reader.connected();
      }
      if (!pending) break;
      std::this_thread::sleep_for(1ms);
      poll_all(*readers);
    }
    try {
      worker_ = std::jthread([this, readers = std::move(readers)](std::stop_token stop) {
        while (!stop.stop_requested()) {
          const bool active = poll_all(*readers);
          std::this_thread::sleep_for(active ? 1ms : 10ms);
        }
      });
    } catch (const std::system_error& error) {
      disconnect_all();
      return rex::Err(ErrorCategory::kPlatform, "Cannot start guitar polling", error.code().value());
    }
    return rex::Ok();
  }

  void Shutdown() override {
    // Stop and join before releasing the connected reading. The reader owns
    // the USB handles, so a second Initialize also starts with a fresh scan.
    const bool running = worker_.joinable();
    worker_ = {};
#if REX_PLATFORM_PROSPERO || defined(GH_REGISTERED_TEST)
    if (running) guitar::release();
#else
    (void)running;
#endif
    disconnect_all();
  }

  uint64_t GetDeviceRevision() const override {
    return revision_.load(std::memory_order_acquire);
  }

  void EnumerateDevices(std::vector<PadDevice>& out) override {
    out.clear();
    std::lock_guard lock(mutex_);
    for (const auto& slot : slots_) {
      if (slot.id == kInvalidPadDeviceID) continue;
      auto& device = out.emplace_back();
      device.id = slot.id;
      device.name = slot.vid ? guitar_name(slot.vid, slot.pid) : "PlayStation guitar";
      device.info.type = is_xbox_guitar(slot.vid, slot.pid) ? PadType::kX360 :
                         is_p3_guitar(slot.vid, slot.pid) ? PadType::kPS3 :
                         (!slot.vid || is_ps5_guitar(slot.vid, slot.pid)) ? PadType::kPS5 : PadType::kPS4;
      device.info.vendor = device.identity.vendor = slot.vid;
      device.info.product = device.identity.product = slot.pid;
      device.whammy_bar = device.whammy_rests = true;
    }
  }

  Result<PadState> GetDeviceState(PadDeviceID id) override {
    std::lock_guard lock(mutex_);
    auto* slot = find(id);
    if (!slot) return rex::Err<PadState>(ErrorCategory::kNotFound, "Guitar disconnected");
    return slot->reading.current();
  }

  Result<PadCapabilities> GetDeviceCapabilities(PadDeviceID id) override {
    std::lock_guard lock(mutex_);
    const auto* slot = find(id);
    if (!slot) {
      return rex::Err<PadCapabilities>(ErrorCategory::kNotFound, "Guitar disconnected");
    }
    PadCapabilities caps;
    caps.subtype = slot->subtype;
    caps.supported.buttons = kPadA | kPadB | kPadY | kPadX | kPadLeftShoulder |
                             kPadDPadUp | kPadDPadDown | kPadDPadLeft | kPadDPadRight |
                             kPadStart | kPadBack;
    caps.supported.thumb_rx = caps.supported.thumb_ry = 32767;
    return caps;
  }

  Result<void> SetDeviceVibration(PadDeviceID id, const PadVibration&) override {
    std::lock_guard lock(mutex_);
    if (!find(id)) return rex::Err(ErrorCategory::kNotFound, "Guitar disconnected");
    return rex::Ok();  // No motors. Never send output reports to a guitar.
  }

  uint16_t TakeDevicePresses(PadDeviceID id) override {
    std::lock_guard lock(mutex_);
    auto* slot = find(id);
    return slot ? std::exchange(slot->reading.presses, uint16_t{0}) : 0;
  }

 private:
  static constexpr size_t kPlayers = 4;
  struct Slot {
    PadDeviceID id{};
    uint16_t vid = 0;
    uint16_t pid = 0;
    uint8_t subtype = 6, channel = 0;
    Reading reading;
  };
  struct Receivers {
    std::array<UsbGuitar, kPlayers> usb;
    UsbGuitar& reader(size_t i) {
#if REX_PLATFORM_PROSPERO || defined(GH_REGISTERED_TEST)
      if (!i && guitar::registered_usb()) return *guitar::registered_usb();
#endif
      return usb[i];
    }
    std::array<std::string, kPlayers> status;
    std::array<std::string, kPlayers> details;
  };

  // All slot state is protected by mutex_. The thread that owns Receivers
  // does not hold it across USB I/O or device discovery.
  Slot* find(PadDeviceID id) {
    if (id != kInvalidPadDeviceID) {
      for (auto& slot : slots_) if (id == slot.id) return &slot;
    }
    return nullptr;
  }

  void update(size_t i, uint16_t vid, uint16_t pid, const GuitarState& state,
              uint8_t subtype = 0, uint8_t channel = 0) {
    if (!subtype) subtype = is_xplorer(vid, pid) ? 7 : 6;
    std::lock_guard lock(mutex_);
    auto& slot = slots_[i];
    if (slot.id == kInvalidPadDeviceID || vid != slot.vid || pid != slot.pid ||
        subtype != slot.subtype || channel != slot.channel) {
      slot = {};
      slot.vid = vid;
      slot.pid = pid;
      slot.subtype = subtype;
      slot.channel = channel;
      slot.id = PadDeviceID{revision_.fetch_add(1, std::memory_order_release) + 1};
    }
    slot.reading.update(to_xinput(state));
  }

  bool poll_all(Receivers& readers) {
    std::array<uint16_t, kPlayers> claimed{};
    for (size_t i = 0; i < kPlayers; ++i) claimed[i] = readers.reader(i).location();
    bool active = false, scan_available = true;
    for (size_t i = 0; i < kPlayers; ++i) {
#if REX_PLATFORM_PROSPERO || defined(GH_REGISTERED_TEST)
      if (!i && guitar::registered_pad()) {
        claimed[0] = guitar::paired_receiver();
        GuitarState sample;
        if (guitar::read_pad(sample)) {
          update(0, 0, 0, sample);
          active = true;
        } else {
          std::lock_guard lock(mutex_);
          disconnect(slots_[0]);
        }
        continue;
      }
#endif
      auto& usb = readers.reader(i);
      // One failed scan covers every empty slot. Each receiver is claimed by
      // bus/address so two of the same model still have independent input.
      if (!claimed[i] && !scan_available) continue;
      const bool was_open = claimed[i] != 0;
      UsbReport report;
      for (int burst = 0; burst < 32 && usb.poll(report, claimed); ++burst) {
        GuitarState state;
        if (!decode_guitar(report.vid, report.pid, report.data, report.size, state, report.subtype)) continue;
#if REX_PLATFORM_PROSPERO || defined(GH_REGISTERED_TEST)
        if (!i) guitar::usb_state(usb, &state);
#endif
        update(i, report.vid, report.pid, state, report.subtype, report.channel);
      }
#if REX_PLATFORM_PROSPERO || defined(GH_REGISTERED_TEST)
      if (!i && !usb.connected()) guitar::usb_state(usb, nullptr);
#endif
      claimed[i] = usb.location();
      if (!claimed[i]) scan_available = false;
      if (usb.connected()) active = true;
      else if (was_open || !claimed[i]) {
        std::lock_guard lock(mutex_);
        disconnect(slots_[i]);
      }
      if (readers.status[i] != usb.status() || readers.details[i] != usb.details()) {
        readers.status[i] = usb.status();
        readers.details[i] = usb.details();
        if (!i || was_open || claimed[i]) {
#if REX_PLATFORM_PROSPERO
          REXHID_INFO("[guitar {}] {}{}{}", i + 1, readers.status[i], readers.details[i].empty() ? "" : " | ",
                      readers.details[i]);
#else
          std::fprintf(stderr, "[guitar %zu] %s\n", i + 1, usb.status());
#endif
        }
      }
    }
    return active;
  }

  void disconnect(Slot& slot) {
    if (slot.id == kInvalidPadDeviceID) return;
    slot = {};
    revision_.fetch_add(1, std::memory_order_release);
  }

  void disconnect_all() {
    std::lock_guard lock(mutex_);
    for (auto& slot : slots_) disconnect(slot);
  }

  std::mutex mutex_;
  std::atomic<uint64_t> revision_{0};
  std::array<Slot, kPlayers> slots_{};
  std::jthread worker_;
};

class GuitarProvider final : public rex::IModule, public rex::IDriverModule {
 public:
  REX_MODULE_SERVES(rex::IDriverModule)

  std::string_view GetName() const override { return "rexhid-guitar"; }
  Result<void> Connect(rex::IInterfaceFactory&) override { return rex::Ok(); }
  void Disconnect() override {}
  Result<void> Init() override { return rex::Ok(); }
  void Shutdown() override {}

  rex::IInterface* QueryInterface(std::string_view name, uint32_t version) override {
    return rex::FindModuleInterface<rex::IDriverModule>(*this, name, version);
  }

  std::span<const rex::DriverRegistration> GetDrivers() const override {
    static constexpr rex::DriverRegistration drivers[] = {
        {rex::DriverType::kInput, "guitar", rex::GraphicsFamily::kNone,
         []() -> std::unique_ptr<rex::IDriver> { return std::make_unique<GuitarDriver>(); }}};
    return drivers;
  }
};

}  // namespace

rex::IModule* guitar_module() noexcept {
  static GuitarProvider provider;
  return &provider;
}

}  // namespace gh

#pragma once

#include <stddef.h>
#include <stdint.h>
#include <span>

namespace gh {

class XplorerInput;

struct UsbReport {
  uint16_t vid = 0;
  uint16_t pid = 0;
  uint8_t data[128]{};
  size_t size = 0;
};

// Single reader. Poll regularly on the input thread and clear held buttons
// when connected() becomes false. A false poll alone means no new report.
class UsbGuitar {
 public:
  UsbGuitar() = default;
  UsbGuitar(const UsbGuitar&) = delete;
  UsbGuitar& operator=(const UsbGuitar&) = delete;
  ~UsbGuitar();

  // The bus and address identify the open receiver, including while it is
  // waiting for its first sample. All readers in a group use one I/O thread.
  uint16_t location() const noexcept { return location_; }
  bool poll(UsbReport& report, std::span<const uint16_t> claimed = {}) noexcept;
  bool connected() const noexcept { return connected_; }
  const char* status() const noexcept { return status_; }
  const char* details() const noexcept { return details_; }
  bool access_denied() const noexcept { return access_denied_; }

 private:
  void scan(std::span<const uint16_t> claimed) noexcept;
  int open_input(int control, const char* control_path, unsigned bus, unsigned address) noexcept;
  void close_input() noexcept;
  XplorerInput* alternate_ = nullptr;
  int fd_ = -1;
  uint16_t location_ = 0;
  uint16_t vid_ = 0;
  uint16_t pid_ = 0;
  size_t read_size_ = 0;
  bool connected_ = false;
  bool access_denied_ = false;
  bool yield_reader_ = false;
  uint16_t prefer_service_ = 0;
  uint64_t deadline_ms_ = 0;
  char status_[80] = "Waiting for USB guitar";
  char details_[192]{};
};

namespace usb_detail {

constexpr size_t kReportSize = 64;  // PS4 and PS5 USB guitar input reports
constexpr size_t kXplorerPacket = 32;  // 20-byte input in a 32-byte endpoint

// Only the Xplorer's first interface carries the guitar. The composite
// device also has interrupt inputs for other functions. Never open those.
inline uint8_t xplorer_endpoint(const uint8_t* config, size_t length) noexcept {
  if (!config || length < 9 || config[0] != 9 || config[1] != 2 ||
      length != static_cast<size_t>(config[2] | (config[3] << 8)) ||
      !config[4] || !config[5]) return 0;
  bool primary = false, seen = false, guitar = false, input = false, output = false;
  for (size_t i = 9; i < length;) {
    const auto* d = config + i;
    if (d[0] < 2 || d[0] > length - i) return 0;
    if (d[1] == 4) {
      if (d[0] < 9) return 0;
      primary = d[2] == 0 && d[3] == 0;
      if (primary) {
        if (seen || d[4] != 2 || d[5] != 0xff || d[6] != 0x5d || d[7] != 1) return 0;
        seen = true;
      }
    } else if (primary && d[1] == 0x21) {
      // XUSB 1.10, alternate guitar (subtype 7).
      if (guitar || d[0] < 5 || d[2] != 0x10 || d[3] != 1 || d[4] != 7) return 0;
      guitar = true;
    } else if (primary && d[1] == 5) {
      if (d[0] < 7 || (d[3] & 3) != 3 || d[4] != kXplorerPacket || d[5] || !d[6])
        return 0;
      if (d[2] == 0x81 && !input) input = true;
      else if (d[2] == 0x02 && !output) output = true;
      else return 0;
    }
    i += d[0];
  }
  return guitar && input && output ? 1 : 0;
}

// USB 2.0, sections 9.6.3, 9.6.5 and 9.6.6. Parse the entire descriptor
// chain before accepting a node. Composite guitars can have audio inputs.
// Return the interrupt IN endpoint number (zero denotes no usable endpoint).
inline uint8_t guitar_endpoint(const uint8_t* config, size_t length) noexcept {
  if (!config || length < 9 || config[0] != 9 || config[1] != 2 ||
      length != static_cast<size_t>(config[2] | (config[3] << 8))) {
    return 0;
  }
  bool hid = false;
  uint8_t endpoint = 0;
  for (size_t i = 9; i < length;) {
    const uint8_t* d = config + i;
    if (d[0] < 2 || d[0] > length - i) return 0;
    if (d[1] == 4) {  // interface, default alternate setting, non-boot HID
      if (d[0] < 9) return 0;
      hid = d[3] == 0 && d[4] != 0 && d[5] == 3 && d[6] == 0 && d[7] == 0;
    } else if (d[1] == 5 && hid) {
      if (d[0] < 7) return 0;
      const unsigned packet = d[4] | (d[5] << 8);
      if (d[2] > 0x80 && d[2] <= 0x8f && (d[3] & 3) == 3 &&
          packet >= kReportSize && packet <= sizeof(UsbReport::data)) {
        if (endpoint != 0) return 0;  // no guessing between interfaces
        endpoint = d[2] & 0x0f;
      }
    }
    i += d[0];
  }
  return endpoint;
}

}  // namespace usb_detail
}  // namespace gh

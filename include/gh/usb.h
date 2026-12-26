#pragma once

#include <stddef.h>
#include <stdint.h>
#include <span>

namespace gh {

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

 private:
  void scan(std::span<const uint16_t> claimed) noexcept;
  int open_input(int control, unsigned bus, unsigned address) noexcept;
  int fd_ = -1;
  uint16_t location_ = 0;
  uint16_t vid_ = 0;
  uint16_t pid_ = 0;
  bool connected_ = false;
  uint64_t deadline_ms_ = 0;
  char status_[80] = "Waiting for USB guitar";
};

namespace usb_detail {

constexpr size_t kReportSize = 64;  // PS4 and PS5 USB guitar input reports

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

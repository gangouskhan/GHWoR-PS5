#include "gh/usb.h"
#include "gh/guitar.h"

#include <algorithm>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <dev/usb/usb_ioctl.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

namespace gh {
namespace {

constexpr uint64_t kRescanMs = 1000;
constexpr uint64_t kSilenceMs = 2000;
constexpr int kReadFlags = O_RDONLY | O_NONBLOCK;

uint64_t now_ms() noexcept {
  timespec t{};
  clock_gettime(CLOCK_MONOTONIC, &t);
  return static_cast<uint64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
}

bool identify(int fd, uint16_t& vid, uint16_t& pid) noexcept {
  usb_device_descriptor desc{};
  if (ioctl(fd, USB_GET_DEVICE_DESC, &desc) != 0) return false;
  if (desc.bLength != sizeof(desc) || desc.bDescriptorType != UDESC_DEVICE) {
    errno = EINVAL;
    return false;
  }
  vid = UGETW(desc.idVendor);
  pid = UGETW(desc.idProduct);
  return true;
}

}  // namespace

UsbGuitar::~UsbGuitar() {
  if (fd_ >= 0) close(fd_);
}

// Only called for device IDs in guitar.cpp. The active descriptor is cached
// by ugen. Never issue control transfers or take an interface from its driver.
int UsbGuitar::open_input(int control, unsigned bus, unsigned address) noexcept {
  const bool xplorer = is_xplorer(vid_, pid_);
  uint8_t config[4096]{};
  usb_gen_descriptor request{};
  request.ugd_data = config;
  request.ugd_maxlen = sizeof(config);
  request.ugd_config_index = USB_UNCONFIG_INDEX;
  if (xplorer) {
    // Use the active index as in the console capture. This is read-only.
    int index = -1;
    if (ioctl(control, USB_GET_CONFIG, &index) == 0 && index >= 0 && index < USB_UNCONFIG_INDEX)
      request.ugd_config_index = static_cast<uint8_t>(index);
  }
  if (ioctl(control, USB_GET_FULL_DESC, &request) != 0) {
    snprintf(status_, sizeof(status_), "USB %04x:%04x config error %d", vid_, pid_, errno);
    return -1;
  }
  const auto parse = xplorer ? usb_detail::xplorer_endpoint : usb_detail::guitar_endpoint;
  const unsigned endpoint = request.ugd_actlen <= sizeof(config) ? parse(config, request.ugd_actlen) : 0;
  if (!endpoint) {
    snprintf(status_, sizeof(status_), "USB %04x:%04x no unique %s input",
             vid_, pid_, xplorer ? "XUSB" : "HID");
    return -1;
  }
  char path[48];
  snprintf(path, sizeof(path), "/dev/usb/%u.%u.%u", bus, address, endpoint);
  const int input = open(path, kReadFlags);
  if (input < 0) {
    snprintf(status_, sizeof(status_), "USB %04x:%04x input open error %d", vid_, pid_, errno);
    return -1;
  }
  // Recheck the original control handle after opening the input node.
  // A hot-unplug between those opens must not redirect reads to a new device.
  uint16_t vid, pid;
  if (!identify(control, vid, pid) || vid != vid_ || pid != pid_) {
    close(input);
    snprintf(status_, sizeof(status_), "USB %04x:%04x input ID unavailable", vid_, pid_);
    return -1;
  }
  int allow_short = 1;  // A guitar's input can be shorter than its endpoint size.
  ioctl(input, USB_SET_RX_SHORT_XFER, &allow_short);
  read_size_ = xplorer ? usb_detail::kXplorerPacket : usb_detail::kReportSize;
  snprintf(status_, sizeof(status_), "USB %04x:%04x waiting for input", vid_, pid_);
  return input;
}

void UsbGuitar::scan(std::span<const uint16_t> claimed) noexcept {
  bool found = false;
  int error = 0;
  // The diagnostic checks both names for endpoint zero. Some PS5 setups
  // expose only the numbered nodes. Probe each physical address once.
  uint8_t seen[256][16]{};
  for (bool alias : {true, false}) {
    DIR* devices = opendir(alias ? "/dev" : "/dev/usb");
    if (!devices) {
      if (alias) error = errno;
      continue;
    }
    while (const dirent* entry = readdir(devices)) {
      unsigned bus, address;
      if (sscanf(entry->d_name, alias ? "ugen%3u.%3u" : "%3u.%3u", &bus, &address) != 2 ||
          bus > 255 || address < 2 || address > 127) continue;
      char name[32], path[48];
      snprintf(name, sizeof(name), alias ? "ugen%u.%u" : "%u.%u.0", bus, address);
      if (strcmp(entry->d_name, name) != 0) continue;
      const uint16_t location = static_cast<uint16_t>((bus << 8) | address);
      if (std::find(claimed.begin(), claimed.end(), location) != claimed.end()) continue;
      auto& byte = seen[bus][address / 8];
      const auto mask = 1u << (address % 8);
      if (byte & mask) continue;
      snprintf(path, sizeof(path), alias ? "/dev/%s" : "/dev/usb/%s", name);
      const int control = open(path, kReadFlags);
      if (control < 0) {
        if (errno == EACCES || errno == EPERM) error = errno;
        continue;
      }
      if (!identify(control, vid_, pid_)) {
        error = errno;
      } else {
        byte |= mask;
        if (guitar_name(vid_, pid_)) {
          found = true;
          fd_ = open_input(control, bus, address);
        }
      }
      close(control);
      if (fd_ >= 0) {
        location_ = location;
        break;
      }
    }
    closedir(devices);
    if (fd_ >= 0) break;
  }
  if (found) return;
  if (error) {
    snprintf(status_, sizeof(status_), "USB discovery incomplete (error %d)", error);
  } else {
    snprintf(status_, sizeof(status_), "No supported USB guitar");
  }
}

bool UsbGuitar::poll(UsbReport& report, std::span<const uint16_t> claimed) noexcept {
  report.size = 0;
  const uint64_t now = now_ms();
  if (fd_ < 0) {
    if (now < deadline_ms_) return false;
    scan(claimed);
    deadline_ms_ = now + (fd_ < 0 ? kRescanMs : kSilenceMs);
    if (fd_ < 0) return false;
  }
  // Read a single report to preserve rapid up/down edges in the receive FIFO.
  ssize_t count = read(fd_, report.data, read_size_);
  // Drain at most the four short status packets seen at Xplorer startup.
  // Never consume a second gameplay sample in the same poll.
  for (int i = 0; i < 4 && count == 3 && read_size_ == usb_detail::kXplorerPacket &&
       report.data[0] != 0; ++i) {
    count = read(fd_, report.data, read_size_);
  }
  if (count > 0) {
    report.vid = vid_;
    report.pid = pid_;
    report.size = static_cast<size_t>(count);
    GuitarState sample;
    if (decode_guitar(vid_, pid_, report.data, report.size, sample)) {
      deadline_ms_ = now + kSilenceMs;
      if (!connected_) {
        snprintf(status_, sizeof(status_), "USB %04x:%04x receiving", vid_, pid_);
        connected_ = true;
      }
      return true;
    }
    if (now < deadline_ms_) return false;
    snprintf(status_, sizeof(status_), "USB %04x:%04x unexpected report %02x (%zu bytes)",
             vid_, pid_, report.data[0], report.size);
  } else if (count < 0 && (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)) {
    if (now < deadline_ms_) return false;
    snprintf(status_, sizeof(status_), "USB %04x:%04x input timed out", vid_, pid_);
  } else {
    snprintf(status_, sizeof(status_), "USB %04x:%04x disconnected (error %d)",
             vid_, pid_, count < 0 ? errno : 0);
  }
  close(fd_);
  fd_ = -1;
  location_ = 0;
  connected_ = false;
  deadline_ms_ = now + kRescanMs;
  return false;
}

}  // namespace gh

// Private to usb_ps5.cpp. Two standard interrupt-IN APIs for the original
// wired Xplorer. The caller has already matched the full XUSB interface.
#pragma once

#include "gh/guitar.h"
#include "gh/usb.h"

#include <sys/types.h>
#include <sys/ioctl.h>
#include <dev/usb/usb_ioctl.h>
#include <dev/usb/usbdi.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <new>

extern "C" {
int sceKernelLoadStartModule(const char*, size_t, const void*, uint32_t, void*, int*);
int sceKernelDlsym(int, const char*, void**);
}

namespace gh {
namespace usb_detail {

inline bool identify(int fd, uint16_t& vid, uint16_t& pid) noexcept {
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

// The system USB module is optional on PS5. Resolve its public entry points
// only when needed. Keep the module loaded for the app lifetime, including
// the transition from Fret Test to the game. No hard import on other setups.
struct Usbd {
  int module = -1;
  int (*init)() = nullptr;
  void (*exit)() = nullptr;
  long (*list)(void***) = nullptr;
  void (*free_list)(void**, int) = nullptr;
  int (*descriptor)(void*, void*) = nullptr;
  uint8_t (*bus)(void*) = nullptr;
  uint8_t (*address)(void*) = nullptr;
  int (*open_device)(void*, void**) = nullptr;
  void (*close_device)(void*) = nullptr;
  int (*claim)(void*, int) = nullptr;
  int (*release)(void*, int) = nullptr;
  int (*interrupt)(void*, uint8_t, uint8_t*, int, int*, unsigned) = nullptr;
  const char* missing = nullptr;

  template<class T>
  void resolve(T& function, const char* name) {
    void* pointer = nullptr;
    if (sceKernelDlsym(module, name, &pointer) == 0 && pointer)
      function = reinterpret_cast<T>(pointer);
    else if (!missing)
      missing = name;
  }

  Usbd() {
    int result = 0;
    module = sceKernelLoadStartModule("/system/common/lib/libSceUsbd.sprx", 0, nullptr, 0, nullptr, &result);
    if (module >= 0 && result < 0) module = result;
    if (module < 0) return;
    resolve(init, "sceUsbdInit");
    resolve(exit, "sceUsbdExit");
    resolve(list, "sceUsbdGetDeviceList");
    resolve(free_list, "sceUsbdFreeDeviceList");
    resolve(descriptor, "sceUsbdGetDeviceDescriptor");
    resolve(bus, "sceUsbdGetBusNumber");
    resolve(address, "sceUsbdGetDeviceAddress");
    resolve(open_device, "sceUsbdOpen");
    resolve(close_device, "sceUsbdClose");
    resolve(claim, "sceUsbdClaimInterface");
    resolve(release, "sceUsbdReleaseInterface");
    resolve(interrupt, "sceUsbdInterruptTransfer");
  }
};
}  // namespace usb_detail

class XplorerInput {
 public:
  XplorerInput() = default;
  XplorerInput(const XplorerInput&) = delete;
  XplorerInput& operator=(const XplorerInput&) = delete;
  ~XplorerInput() {
    close_fs();
    if (device_) {
      if (claimed_) api_->release(device_, 0);
      api_->close_device(device_);
    }
    if (api_) api_->exit();
  }

  const char* route() const { return api_ ? "USBD" : "USB FS"; }
  bool service() const { return api_ != nullptr; }

  bool begin(int control, const char* path, unsigned bus, unsigned address, bool service_first,
             int direct_error, char* details, size_t capacity) {
    char fs[42] = "skipped", service[64] = "skipped";
    bool ok = false;
    if (!service_first) {
      ok = begin_fs(control, path, fs);
      if (!ok) close_fs();
    }
    if (!ok && !replaced_) ok = begin_service(bus, address, service);
    snprintf(details, capacity, "Xplorer %u.%u ep=81 direct=%d usb_fs=%s%s usbd=%s",
             bus, address, direct_error, read_only_ ? "read-only/" : "", fs, service);
    return ok;
  }

  // Returns a packet length or a negative errno. Never returns data from a
  // cancelled transfer or from a different interface.
  int receive(uint8_t* out) {
    if (device_) {
      int got = 0;
      const int rc = api_->interrupt(device_, kIn, out, kPacket, &got, 8);
      if (rc == -7) return -EAGAIN;  // libusb timeout
      if (rc) { transfer_error_ = rc; return -EIO; }
      if (got < 0 || got > kPacket) return -EIO;
      return got ? got : -EAGAIN;
    }
    usb_fs_complete done{};
    if (ioctl(fs_fd_, USB_FS_COMPLETE, &done) < 0)
      return errno == EBUSY ? -EAGAIN : -errno;
    pending_ = false;
    if (done.ep_index || ep_.aFrames > 1 || length_ > sizeof(bytes_)) return -EIO;
    if (ep_.status && ep_.status != USB_ERR_TIMEOUT) {
      transfer_error_ = ep_.status;
      return ep_.status == USB_ERR_CANCELLED ? -ENODEV : -EIO;
    }
    const int got = !ep_.status && ep_.aFrames == 1 ? static_cast<int>(length_) : 0;
    if (got) memcpy(out, bytes_, got);
    if (!submit()) { transfer_error_ = errno; return -EIO; }
    return got ? got : -EAGAIN;
  }
  int transfer_error() const { return transfer_error_; }

 private:
  static constexpr uint8_t kIn = 0x81;
  static constexpr int kPacket = usb_detail::kXplorerPacket;
  int fs_fd_ = -1, transfer_error_ = 0;
  bool initialized_ = false, opened_ = false, pending_ = false, replaced_ = false, read_only_ = false;
  usb_fs_endpoint ep_{};
  uint8_t bytes_[kPacket]{};
  void* buffer_ = bytes_;
  uint32_t length_ = 0;
  const usb_detail::Usbd* api_ = nullptr;
  void* device_ = nullptr;
  bool claimed_ = false;

  bool submit() {
    length_ = sizeof(bytes_);
    ep_.aFrames = 0;
    ep_.status = 0;
    usb_fs_start start{};
    pending_ = ioctl(fs_fd_, USB_FS_START, &start) == 0;
    return pending_;
  }

  void close_fs() {
    if (fs_fd_ < 0) return;
    usb_fs_stop stop{};
    usb_fs_close end{};
    usb_fs_uninit finish{};
    if (pending_) ioctl(fs_fd_, USB_FS_STOP, &stop);
    if (opened_) ioctl(fs_fd_, USB_FS_CLOSE, &end);
    if (initialized_) ioctl(fs_fd_, USB_FS_UNINIT, &finish);
    close(fs_fd_);
    fs_fd_ = -1;
  }

  bool begin_fs(int control, const char* path, char (&result)[42]) {
    auto fail = [&](const char* step, int error) {
      snprintf(result, sizeof(result), "%s(%d)", step, error);
      return false;
    };
    // FreeBSD libusb opens a separate read/write transfer handle. We only
    // submit interrupt IN on 0x81. No device writes or configuration changes.
    fs_fd_ = open(path, O_RDWR | O_NONBLOCK);
    if (fs_fd_ < 0 && (errno == EACCES || errno == EPERM)) {
      // Some hosts also support interrupt IN with just read access.
      // The SDK still checks the requested endpoint at USB_FS_OPEN.
      fs_fd_ = open(path, O_RDONLY | O_NONBLOCK);
      read_only_ = fs_fd_ >= 0;
    }
    if (fs_fd_ < 0) return fail("handle", errno);
    uint16_t vid = 0, pid = 0;
    if (!usb_detail::identify(control, vid, pid) || !is_xplorer(vid, pid) ||
        !usb_detail::identify(fs_fd_, vid, pid) || !is_xplorer(vid, pid)) {
      replaced_ = true;
      return fail("changed", ENODEV);
    }
    usb_fs_init init{};
    init.pEndpoints = &ep_;
    init.ep_index_max = 1;
    if (ioctl(fs_fd_, USB_FS_INIT, &init) != 0) return fail("init", errno);
    initialized_ = true;
    usb_fs_open request{};
    request.max_bufsize = kPacket;
    request.max_frames = 1;
    request.ep_no = kIn;
    if (ioctl(fs_fd_, USB_FS_OPEN, &request) != 0) return fail("open", errno);
    opened_ = true;
    if (request.max_frames != 1 || request.max_bufsize < kPacket ||
        (request.max_packet_length && request.max_packet_length != kPacket))
      return fail("packet", EINVAL);
    ep_.ppBuffer = &buffer_;
    ep_.pLength = &length_;
    ep_.nFrames = 1;
    ep_.flags = USB_FS_FLAG_SINGLE_SHORT_OK | USB_FS_FLAG_MULTI_SHORT_OK;
    ep_.timeout = 500;
    if (!submit()) return fail("start", errno);
    snprintf(result, sizeof(result), "active");
    return true;
  }

  bool begin_service(unsigned bus, unsigned address, char (&result)[64]) {
    static const usb_detail::Usbd api;
    auto fail = [&](const char* step, int code) {
      snprintf(result, sizeof(result), "%s(%d)", step, code);
      return false;
    };
    if (api.module < 0) {
      snprintf(result, sizeof(result), "load(0x%08x)", unsigned(api.module));
      return false;
    }
    if (api.missing) {
      snprintf(result, sizeof(result), "missing(%s)", api.missing);
      return false;
    }
    int rc = api.init();
    if (rc) return fail("init", rc);
    api_ = &api;
    void** list = nullptr;
    const long count = api.list(&list);
    if (count < 0 || !list) return fail("list", static_cast<int>(count));
    if (count > 256 * 127) {
      api.free_list(list, 1);
      return fail("count", EINVAL);
    }
    rc = -4;  // LIBUSB_ERROR_NO_DEVICE
    for (long i = 0; i < count; ++i) {
      void* d = list[i];
      if (!d || api.bus(d) != bus || api.address(d) != address) continue;
      usb_device_descriptor desc{};
      rc = api.descriptor(d, &desc);
      if (rc || desc.bLength != sizeof(desc) || desc.bDescriptorType != UDESC_DEVICE ||
          !is_xplorer(UGETW(desc.idVendor), UGETW(desc.idProduct))) {
        if (!rc) rc = -4;
        break;
      }
      rc = api.open_device(d, &device_);
      break;
    }
    api.free_list(list, 1);
    if (rc || !device_) return fail("device", rc);
    rc = api.claim(device_, 0);
    if (rc) return fail("claim", rc);
    claimed_ = true;
    snprintf(result, sizeof(result), "active");
    return true;
  }
};
}  // namespace gh

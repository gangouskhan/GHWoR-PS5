#pragma once

// Host-side USB transfer and system library. A different, unrelated USB
// device is deliberately first in the list. It must never be opened.
#include <dev/usb/usbdi.h>
#include <new>

enum class Route { Direct, SystemHid, HidChanged, Fs, ReadOnly, Usbd, Denied, Changed, ShortPacket, StartError, TransferError, NoModule };
static unsigned packet_size = 32;
static int interface_id = 0;
static uint8_t endpoint_id = 0x81;
static uint16_t expected_vid = 0x1430, expected_pid = 0x4748;
static Route route = Route::Direct;
static usb_fs_endpoint* endpoint;
static bool fs_open, pending, module_ok, usbd_open, usbd_claimed, registered;
static bool deny_service_claim;
static int module_loads, device_opens, interrupts, fs_submits, uninitializations;
static ssize_t fake_input(void* p, size_t length);

static int usb_fs_test(int request, void* arg) {
  switch (request) {
    case USB_FS_INIT: {
      assert(!endpoint && !fs_open && !pending);
      auto* init = static_cast<usb_fs_init*>(arg);
      assert(init->ep_index_max == 1 && init->pEndpoints);
      endpoint = init->pEndpoints;
      break;
    }
    case USB_FS_OPEN: {
      auto* params = static_cast<usb_fs_open*>(arg);
      assert(endpoint && !fs_open && params->ep_no == endpoint_id && params->ep_index == 0);
      assert(params->max_frames == 1 && params->max_bufsize == packet_size);
      if (route == Route::Usbd || route == Route::Denied || route == Route::NoModule) {
        errno = EPERM;
        return -1;
      }
      params->max_packet_length = route == Route::ShortPacket ? 16 : packet_size;
      fs_open = true;
      break;
    }
    case USB_FS_START:
      assert(fs_open && !pending && *endpoint->pLength == packet_size && endpoint->nFrames == 1);
      assert(endpoint->timeout == 500 && endpoint->flags == 3 && !endpoint->aFrames);
      if (route == Route::StartError) { errno = EIO; return -1; }
      pending = true;
      ++fs_submits;
      break;
    case USB_FS_COMPLETE: {
      assert(pending);
      const auto n = fake_input(*endpoint->ppBuffer, *endpoint->pLength);
      if (n < 0 && errno == EAGAIN) { errno = EBUSY; return -1; }
      pending = false;
      endpoint->status = n < 0 ? USB_ERR_CANCELLED : n == 0 ? USB_ERR_TIMEOUT : 0;
      endpoint->aFrames = n > 0 ? 1 : 0;
      *endpoint->pLength = n > 0 ? n : 0;
      if (route == Route::TransferError) *endpoint->pLength = packet_size + 1;
      break;
    }
    case USB_FS_STOP:
      assert(pending);
      pending = false;
      break;
    case USB_FS_CLOSE:
      assert(fs_open && !pending);
      fs_open = false;
      break;
    case USB_FS_UNINIT:
      assert(!pending && !fs_open && endpoint);
      endpoint = nullptr;
      ++uninitializations;
      break;
    default: assert(false);
  }
  return 0;
}

static int usb_devices[3]{};
static void* usb_list[] = {usb_devices, usb_devices+1, usb_devices+2};
extern "C" int sceKernelLoadStartModule(const char* path, size_t, const void*, uint32_t, void*, int*) {
  assert(!strcmp(path, "/system/common/lib/libSceUsbd.sprx"));
  ++module_loads;
  return route == Route::NoModule ? int(0x80020063u) : 5;
}

extern "C" int sceKernelDlsym(int module, const char* name, void** out) {
  assert(module == 5);
  auto resolve = [&](auto fn) { *out = reinterpret_cast<void*>(+fn); return 0; };
  if (!strcmp(name, "sceUsbdInit")) return resolve([]() -> int {
    assert(!module_ok && !endpoint);
    module_ok = true;
    return 0;
  });
  if (!strcmp(name, "sceUsbdExit")) return resolve([]() {
    assert(module_ok && !registered && !usbd_open);
    module_ok = false;
  });
  if (!strcmp(name, "sceUsbdGetDeviceList")) return resolve([](void*** list) -> long {
    assert(module_ok && !registered);
    *list = usb_list;
    registered = true;
    return 3;
  });
  if (!strcmp(name, "sceUsbdFreeDeviceList")) return resolve([](void** list, int unref) {
    assert(registered && list == usb_list && unref == 1);
    registered = false;
  });
  if (!strcmp(name, "sceUsbdGetBusNumber")) return resolve([](void* d) -> uint8_t {
    return d == usb_list[0] ? 2 : 1;
  });
  if (!strcmp(name, "sceUsbdGetDeviceAddress")) return resolve([](void* d) -> uint8_t {
    return d == usb_list[1] ? 3 : 2;
  });
  if (!strcmp(name, "sceUsbdGetDeviceDescriptor")) return resolve([](void* d, void* out) -> int {
    assert(registered && d == usb_list[2]);
    auto* desc = static_cast<usb_device_descriptor*>(out);
    desc->bLength = 18;
    desc->bDescriptorType = 1;
    desc->idVendor[0] = expected_vid & 255;
    desc->idVendor[1] = expected_vid >> 8;
    desc->idProduct[0] = expected_pid & 255;
    desc->idProduct[1] = expected_pid >> 8;
    return 0;
  });
  if (!strcmp(name, "sceUsbdOpen")) return resolve([](void* d, void** out) -> int {
    assert(registered && d == usb_list[2] && !usbd_open);
    ++device_opens;
    *out = d;
    usbd_open = true;
    return 0;
  });
  if (!strcmp(name, "sceUsbdClaimInterface")) return resolve([](void* h, int index) -> int {
    assert(usbd_open && !registered && h == usb_list[2] && index == interface_id);
    if (route == Route::Denied || deny_service_claim) return -3;
    usbd_claimed = true;
    return 0;
  });
  if (!strcmp(name, "sceUsbdReleaseInterface")) return resolve([](void* h, int index) -> int {
    assert(usbd_claimed && h == usb_list[2] && index == interface_id);
    usbd_claimed = false;
    return 0;
  });
  if (!strcmp(name, "sceUsbdClose")) return resolve([](void* h) {
    assert(h == usb_list[2] && !usbd_claimed && usbd_open);
    usbd_open = false;
  });
  if (!strcmp(name, "sceUsbdInterruptTransfer"))
    return resolve([](void* h, uint8_t input, uint8_t* out, int size, int* got, unsigned timeout) -> int {
      assert(h == usb_list[2] && input == endpoint_id && usbd_claimed && unsigned(size) == packet_size && timeout == 8);
      ++interrupts;
      *got = static_cast<int>(fake_input(out, size));
      if (*got < 0) return errno == EAGAIN ? -7 : -4;
      return 0;
    });
  assert(false);
  return -1;
}

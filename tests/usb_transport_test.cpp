// Exercise the production transport against a simulated FreeBSD USB bus.
#include <dev/usb/usb_ioctl.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include "fixture/xplorer.h"
#include "fixture/xplorer_reader.h"

static unsigned long now_ms_test = 500;
static int clock_gettime_test(int clock_id, timespec* t) {
  assert(clock_id == CLOCK_MONOTONIC);
  t->tv_sec = now_ms_test / 1000;
  t->tv_nsec = (now_ms_test % 1000) * 1000000;
  return 0;
}

enum class Device { Actual, Other, Busy, DirectoryError, Mismatch, Xplorer, NumberedOnly };
static Device device = Device::Actual;
static bool numbered = false;
static unsigned startup = 0;
static bool xbox() { return device == Device::Xplorer || device == Device::NumberedOnly; }
enum class Transfer { Valid, Invalid, Again, Intr, Eof, Failed };
static Transfer transfer = Transfer::Valid;
static int opened = 0, index_entry = 0, enumerated = 0, id_reads = 0,
           cfg_reads = 0, in_reads = 0;
DIR* opendir_test(const char* n) {
  numbered = !strcmp(n, "/dev/usb");
  assert(numbered || !strcmp(n, "/dev"));
  if (device == Device::DirectoryError) {
    errno = EPERM;
    return nullptr;
  }
  index_entry = 0;
  if (!numbered) ++enumerated;
  return reinterpret_cast<DIR*>(&index_entry);
}
int closedir_test(DIR*) { return 0; }
dirent* readdir_test(DIR*) {
  static dirent entry;
  if (numbered) {
    static const char* nodes[] = {"1.2.1", "1.2.02", "1.2", "1.2.0x", "1.2.0"};
    if (index_entry == 5) return nullptr;
    strcpy(entry.d_name, nodes[index_entry++]);
    return &entry;
  }
  if (device == Device::NumberedOnly) return nullptr;
  static const char* names[] = {".",        "..",        "uhid0",
                                "ugen1.1",  "ugen1.255", "ugen1.2.3",
                                "ugen-1.3", "ugen1.2"};
  if (index_entry == 8) return nullptr;
  strcpy(entry.d_name, names[index_entry++]);
  return &entry;
}
int open_test(const char* path, int flags) {
  if (flags == (O_RDWR | O_NONBLOCK)) {
    assert(xbox() && route != Route::Direct);
    assert(!strcmp(path, numbered ? "/dev/usb/1.2.0" : "/dev/ugen1.2"));
    if (route == Route::Denied || route == Route::NoModule || route == Route::ReadOnly) {
      errno = EACCES;
      return -1;
    }
    ++opened;
    return 25;
  }
  assert(flags == (O_RDONLY | O_NONBLOCK));
  if (!strcmp(path, "/dev/ugen1.2") || !strcmp(path, "/dev/usb/1.2.0")) {
    assert(numbered == (device == Device::NumberedOnly));
    if (opened && (route == Route::ReadOnly || route == Route::Denied || route == Route::NoModule)) {
      ++opened;
      return 25;
    }
    ++opened;
    id_reads = 0;
    return 23;
  }
  assert(!strcmp(path, "/dev/usb/1.2.1"));
  assert(device != Device::Other);
  if (device == Device::Busy || (xbox() && route != Route::Direct)) {
    errno = EACCES;
    return -1;
  }
  ++opened;
  return 24;
}
int close_test(int fd) {
  assert(fd == 23 || fd == 24 || fd == 25);
  if (fd == 25) assert(!endpoint);
  --opened;
  assert(opened >= 0);
  return 0;
}
int ioctl_test(int fd, int req, void* ptr) {
  if (fd == 25 && req != USB_GET_DEVICE_DESC) return usb_fs_test(req, ptr);
  if (req == USB_GET_DEVICE_DESC) {
    assert(fd == 23 || fd == 25);
    ++id_reads;
    auto& dd = *static_cast<usb_device_descriptor*>(ptr);
    dd.bLength = 18;
    dd.bDescriptorType = 1;
    dd.idVendor[0] = 0x6f;
    dd.idVendor[1] = 0x0e;
    dd.idProduct[0] = 0x49;
    dd.idProduct[1] = 0x02;
    if (xbox()) {
      dd.idVendor[0] = 0x30;
      dd.idVendor[1] = 0x14;
      dd.idProduct[0] = 0x48;
      dd.idProduct[1] = 0x47;
    }
    if (device == Device::Other || (device == Device::Mismatch && id_reads > 1) ||
        (fd == 25 && route == Route::Changed))
      dd.idVendor[0] = 0;
    return 0;
  }
  if (req == USB_GET_CONFIG) {
    assert(xbox() && fd == 23);
    *static_cast<int*>(ptr) = 0;
    return 0;
  }
  if (req == USB_GET_FULL_DESC) {
    assert(device != Device::Other);
    ++cfg_reads;
    assert(fd == 23);
    auto& gd = *static_cast<usb_gen_descriptor*>(ptr);
    if (xbox()) {
      assert(gd.ugd_maxlen >= sizeof(xplorer_config) && gd.ugd_config_index == 0);
      memcpy(gd.ugd_data, xplorer_config, sizeof(xplorer_config));
      gd.ugd_actlen = sizeof(xplorer_config);
      return 0;
    }
    const uint8_t cfg[]{9, 2, 25, 0, 1, 1, 0, 0x80, 50, 9,  4, 3, 0,
                        1, 3, 0,  0, 0, 7, 5, 0x81, 3,  64, 0, 1};
    assert(gd.ugd_maxlen >= sizeof(cfg));
    assert(gd.ugd_config_index == 0xff);
    memcpy(gd.ugd_data, cfg, sizeof(cfg));
    gd.ugd_actlen = sizeof(cfg);
    return 0;
  }
  assert(req == USB_SET_RX_SHORT_XFER && fd == 24 &&
         *static_cast<int*>(ptr) == 1);
  return 0;
}
ssize_t read_test(int fd, void* p, size_t length) {
  assert(fd == 24 && (xbox() ? length == 32 : (length == 64 && device == Device::Actual)));
  return fake_input(p, length);
}
static ssize_t fake_input(void* p, size_t length) {
  ++in_reads;
  if (transfer == Transfer::Again) {
    errno = EAGAIN;
    return -1;
  }
  if (transfer == Transfer::Intr) {
    errno = EINTR;
    return -1;
  }
  if (transfer == Transfer::Failed) {
    errno = ENXIO;
    return -1;
  }
  if (transfer == Transfer::Eof) {
    return 0;
  }
  auto data = static_cast<uint8_t*>(p);
  memset(data, 0, length);
  if (xbox()) {
    if (startup < 4) {
      constexpr uint8_t ids[] = {1, 2, 3, 8};
      data[0] = ids[startup++];
      return 3;
    }
    data[1] = transfer == Transfer::Valid ? 20 : 19;
    data[2] = 2;
    data[3] = 0xb0;
    data[11] = 0x80;
    return 20;
  }
  data[0] = transfer == Transfer::Valid ? 0x01 : 0x07;
  data[8] = 0x0f;
  data[43] = 0x0b;
  return length;
}

#define clock_gettime clock_gettime_test
#define opendir opendir_test
#define readdir readdir_test
#define closedir closedir_test
#define open open_test
#define close close_test
#define read read_test
#define ioctl ioctl_test
#include "../src/usb_ps5.cpp"

int main(int argc, char** argv) {
  if (argc == 2 && !strcmp(argv[1], "--no-module")) {
    device = Device::Xplorer;
    route = Route::NoModule;
    gh::UsbGuitar guitar;
    gh::UsbReport r;
    assert(!guitar.poll(r) && guitar.access_denied() && opened == 0);
    assert(strstr(guitar.details(), "direct=13 usb_fs=read-only/open(1) usbd=load(0x80020063)"));
    now_ms_test += 1000;
    assert(!guitar.poll(r) && module_loads == 1 && opened == 0);
    return 0;
  }
  {
    gh::UsbGuitar u;
    gh::UsbReport r;
    device = Device::Other;
    assert(!u.poll(r) && !u.connected() && opened == 0 && cfg_reads == 0);
    assert(!u.poll(r) && enumerated == 1);
    device = Device::Busy;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 0 && in_reads == 0);
    device = Device::DirectoryError;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 0 && in_reads == 0);
    device = Device::Mismatch;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 0 && in_reads == 0);
    device = Device::Actual;
    transfer = Transfer::Again;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 1 && in_reads == 1);
    transfer = Transfer::Valid;
    assert(u.poll(r) && u.connected() && opened == 1 && r.size == 64 &&
           r.data[43] == 0xb && r.vid == 0x0e6f && r.pid == 0x0249);
    assert(u.location() == 0x0102);
    gh::UsbGuitar second;
    const uint16_t claimed[] = {u.location()};
    assert(!second.poll(r, claimed) && !second.location() && opened == 1);
    transfer = Transfer::Intr;
    assert(!u.poll(r) && u.connected() && opened == 1);
    transfer = Transfer::Again;
    now_ms_test += 1999;
    assert(!u.poll(r) && u.connected() && opened == 1);
    ++now_ms_test;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    assert(!u.location());
    transfer = Transfer::Invalid;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 1);
    now_ms_test += 2000;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(u.poll(r) && u.connected() && opened == 1);
    transfer = Transfer::Failed;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(u.poll(r) && u.connected() && opened == 1);
    transfer = Transfer::Eof;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(u.poll(r) && u.connected() && opened == 1);
  }
  assert(opened == 0);
  for (auto kind : {Device::Xplorer, Device::NumberedOnly}) {
    device = kind;
    startup = 0;
    gh::UsbGuitar guitar;
    gh::UsbReport r;
    const int before = in_reads;
    transfer = Transfer::Valid;
    assert(guitar.poll(r) && guitar.connected() && in_reads == before + 5);
    assert(guitar.location() == 0x0102 && r.size == 20 && r.vid == 0x1430 && r.pid == 0x4748);
    gh::GuitarState state;
    assert(gh::decode_guitar(r.vid, r.pid, r.data, r.size, state));
    assert(state.frets == 7 && state.down && state.whammy == -32768);
    transfer = Transfer::Invalid;
    assert(!guitar.poll(r) && guitar.connected());
    transfer = Transfer::Eof;
    assert(!guitar.poll(r) && !guitar.connected() && !guitar.location() && opened == 0);
    now_ms_test += 1000;
    transfer = Transfer::Valid;
    assert(guitar.poll(r) && guitar.connected() && opened == 1);
  }
  assert(opened == 0);
  assert(!module_loads && !fs_submits && !device_opens);
  device = Device::Xplorer;
  for (auto backend : {Route::Fs, Route::ReadOnly, Route::Usbd, Route::ShortPacket, Route::StartError}) {
    route = backend;
    startup = 0;
    gh::UsbGuitar guitar;
    gh::UsbReport r;
    transfer = Transfer::Valid;
    const int before = in_reads;
    for (int i = 0; i < 4; ++i) {
      assert(!guitar.poll(r) && !guitar.connected() && guitar.location() == 0x0102);
      now_ms_test += 4;
    }
    assert(guitar.poll(r) && guitar.connected() && !guitar.access_denied());
    assert(in_reads == before + 5 && r.size == 20 && r.vid == 0x1430 && r.pid == 0x4748);
    assert(strstr(guitar.details(), "direct=13"));
    if (route == Route::Fs || route == Route::ReadOnly) {
      assert(fs_submits >= 6 && !module_loads && strstr(guitar.status(), "via USB FS"));
    } else {
      assert(strstr(guitar.status(), "via USBD") && !endpoint);
      int count = interrupts;
      assert(!guitar.poll(r) && interrupts == count);
    }
    transfer = Transfer::Again;
    assert(!guitar.poll(r) && guitar.connected());
    transfer = Transfer::Failed;
    assert(!guitar.poll(r) && !guitar.connected() && !guitar.location() && !opened);
    assert(!module_ok && !usbd_claimed && !usbd_open && !endpoint);
  }
  assert(uninitializations == 5);
  route = Route::Changed;
  {
    gh::UsbGuitar guitar;
    gh::UsbReport r;
    const int count = device_opens;
    assert(!guitar.poll(r) && !opened && count == device_opens && strstr(guitar.details(), "changed"));
  }
  route = Route::Denied;
  {
    gh::UsbGuitar guitar;
    gh::UsbReport r;
    assert(!guitar.poll(r) && guitar.access_denied() && !guitar.connected() && !opened);
    assert(!module_ok && strstr(guitar.details(), "direct=13 usb_fs=read-only/open(1) usbd=claim(-3)"));
    route = Route::TransferError;
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(!guitar.poll(r) && !guitar.connected() && !opened && !endpoint);
    now_ms_test += 1000;
    assert(guitar.poll(r) && guitar.connected() && strstr(guitar.status(), "via USBD"));
  }
  assert(!endpoint && !module_ok && !opened);
  puts("mocked PS5 driver passed");
}

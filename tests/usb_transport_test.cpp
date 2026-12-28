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
static bool p3() {
  return (expected_vid == 0x12ba && expected_pid == 0x0100) ||
         (expected_vid == 0x1430 && expected_pid == 0x474c);
}
enum class Transfer { Valid, Invalid, Again, Intr, Eof, Failed };
static Transfer transfer = Transfer::Valid;
static int opened = 0, index_entry = 0, enumerated = 0, id_reads = 0,
           cfg_reads = 0, in_reads = 0, direct_error = EACCES;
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
    assert(route != Route::Direct);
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
  if (!strcmp(path, "/dev/uhid15")) {
    assert(!xbox() && (route == Route::SystemHid || route == Route::HidChanged));
    ++opened;
    return 26;
  }
  assert(!strcmp(path, endpoint_id == 0x85 ? "/dev/usb/1.2.5" : "/dev/usb/1.2.1"));
  assert(device != Device::Other);
  if (device == Device::Busy || route != Route::Direct) {
    errno = direct_error;
    return -1;
  }
  ++opened;
  return 24;
}
int close_test(int fd) {
  assert(fd == 23 || fd == 24 || fd == 25 || fd == 26);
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
    dd.idVendor[0] = expected_vid & 255;
    dd.idVendor[1] = expected_vid >> 8;
    dd.idProduct[0] = expected_pid & 255;
    dd.idProduct[1] = expected_pid >> 8;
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
  if (req == USB_GET_IFACE_DRIVER) {
    auto& query = *static_cast<usb_gen_descriptor*>(ptr);
    assert(!xbox() && fd == 23 && query.ugd_iface_index == (p3() ? 0 : 1));
    const char* value = route == Route::SystemHid || route == Route::HidChanged ?
        (route == Route::HidChanged && id_reads > 1 ? "uhid16" : "uhid15: <guitar>") :
        "uhid0/../unrelated";
    assert(query.ugd_maxlen > strlen(value));
    strcpy(static_cast<char*>(query.ugd_data), value);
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
    if (p3()) {
      // Multi-platform Les Paul receiver. Capacity can exceed input length.
      const auto size = static_cast<uint8_t>(packet_size);
      const uint8_t cfg[]{9, 2, 41, 0, 1, 1, 0, 0x80, 250, 9, 4, 0, 0, 2, 3, 0, 0, 0,
                          9, 0x21, 0x10, 1, 0, 1, 0x22, 0x89, 0,
                          7, 5, 0x81, 3, size, 0, 1, 7, 5, 2, 3, size, 0, 1};
      assert(gd.ugd_maxlen >= sizeof(cfg) && gd.ugd_config_index == 0xff);
      memcpy(gd.ugd_data, cfg, sizeof(cfg));
      gd.ugd_actlen = sizeof(cfg);
      return 0;
    }
    const uint8_t cfg[]{9, 2, 41, 0, 2, 1, 0, 0x80, 50,
                        9, 4, 0, 0, 1, 1, 2, 0, 0, 7, 5, 0x83, 1, 64, 0, 1,
                        9, 4, 3, 0, 1, 3, 0, 0, 0, 7, 5, endpoint_id, 3, 64, 0, 1};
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
  assert(fd == 24 || (fd == 26 && route == Route::SystemHid));
  assert(xbox() ? length == 32 : (length == (p3() ? packet_size : 64) && device == Device::Actual));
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
  if (p3()) {
    assert(length >= 27);
    data[0] = 6;
    data[1] = 0x0a;
    data[2] = 4;
    data[5] = 128;
    data[20] = 2;
    return transfer == Transfer::Valid ? 27 : 26;
  }
  data[0] = transfer == Transfer::Valid ? 0x01 : 0x07;
  const bool ps4 = expected_pid == 0x024a || expected_pid == 0x8510 || expected_pid == 0x5500 ||
                   expected_pid == 0x1500 || expected_pid == 0x8500;
  data[ps4 ? 5 : 8] = 0x0f;
  data[ps4 ? 46 : 43] = 0x0b;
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

// Use the real discovery path, with a single working reader on the bus.
// Exercise all initial preferences on every supported USB family.
void test_fallbacks() {
  using gh::UsbRoute;
  assert(!opened && !endpoint && !module_ok && !pending);
  startup = 4;  // startup messages are covered separately
  gh::UsbReport packet;
  for (const auto first : {UsbRoute::direct, UsbRoute::hid, UsbRoute::fs, UsbRoute::usbd}) {
    if (xbox() && first == UsbRoute::hid) continue;
    gh::UsbGuitar reader;
    reader.prefer(expected_vid, expected_pid, first);
    route = first == UsbRoute::fs ? Route::Usbd : Route::Fs;
    deny_service_claim = first == UsbRoute::usbd;
    transfer = Transfer::Valid;
    assert(reader.poll(packet) && reader.connected() && !reader.access_denied());
    assert(reader.route() == (first == UsbRoute::fs ? UsbRoute::usbd : UsbRoute::fs));
    assert(strstr(reader.details(), "direct=13"));
    if (first == UsbRoute::usbd) {
      assert(strstr(reader.details(), "usbd=claim(-3)") && strstr(reader.details(), "first=USBD"));
      assert(!usbd_open && !usbd_claimed && !module_ok);
    }
    if (first == UsbRoute::fs)
      assert(strstr(reader.details(), "usb_fs=open(1)") && !endpoint);
    deny_service_claim = false;
  }
  // All the opens succeed but only the last method sends valid packets.
  // This must complete before the short automatic reconnect countdown.
  {
    gh::UsbGuitar reader;
    const auto start = now_ms_test;
    for (auto method : {Route::Direct, Route::SystemHid, Route::Fs}) {
      if (xbox() && method == Route::SystemHid) continue;
      route = method;
      transfer = method == Route::SystemHid ? Transfer::Invalid : Transfer::Again;
      assert(!reader.poll(packet) && !reader.connected() && reader.location());
      assert(reader.route() == (method == Route::Direct ? UsbRoute::direct :
             method == Route::SystemHid ? UsbRoute::hid : UsbRoute::fs));
      now_ms_test += 550;
      assert(!reader.poll(packet) && !reader.connected() && !reader.location() && !opened);
      assert(strstr(reader.details(), "fallback=1") && !endpoint && !module_ok);
      now_ms_test += 20;
    }
    transfer = Transfer::Valid;
    route = Route::Usbd;
    assert(reader.poll(packet) && reader.connected() && reader.route() == UsbRoute::usbd);
    assert(now_ms_test - start < 2700);
  }
  {
    gh::UsbGuitar reader;
    reader.prefer(expected_vid, expected_pid, UsbRoute::usbd);
    route = Route::Fs;
    transfer = Transfer::Again;
    assert(!reader.poll(packet) && reader.route() == UsbRoute::usbd);
    now_ms_test += 550;
    assert(!reader.poll(packet) && !opened && !usbd_open && !module_ok);
    now_ms_test += 20;
    transfer = Transfer::Valid;
    assert(reader.poll(packet) && reader.route() == UsbRoute::fs);
    assert(strstr(reader.details(), "usbd=tried") && strstr(reader.status(), "receiving via USB FS"));
  }
  if (!xbox()) {
    gh::UsbGuitar reader;
    reader.prefer(expected_vid, expected_pid, UsbRoute::hid);
    route = Route::SystemHid;
    assert(reader.poll(packet) && reader.route() == UsbRoute::hid);
    assert(strstr(reader.details(), "direct=skipped") && strstr(reader.details(), "first=HID"));
  }
  // A missing input node with the original receiver still present can use FS.
  for (int error : {ENXIO, ENOENT, EPERM}) {
    gh::UsbGuitar reader;
    direct_error = error;
    route = Route::Fs;
    assert(reader.poll(packet) && reader.route() == UsbRoute::fs && !reader.access_denied());
  }
  direct_error = EACCES;
  assert(!opened && !usbd_open && !endpoint && !pending && !module_ok);
}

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
    guitar.prefer(0x1430, 0x4748, gh::UsbRoute::usbd);
    route = Route::Fs;
    startup = 4;
    now_ms_test += 1000;
    assert(guitar.poll(r) && guitar.route() == gh::UsbRoute::fs && module_loads == 1);
    return 0;
  }
  {
    gh::UsbGuitar u;
    gh::UsbReport r;
    expected_vid = 0x0e6f; expected_pid = 0x0249;
    packet_size = 64;
    interface_id = 3;
    device = Device::Other;
    assert(!u.poll(r) && !u.connected() && opened == 0 && cfg_reads == 0);
    assert(!u.poll(r) && enumerated == 1);
    device = Device::Busy; route = Route::Changed;
    now_ms_test += 1000;
    assert(!u.poll(r) && !u.connected() && opened == 0 && in_reads == 0);
    route = Route::Direct;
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
    assert(!u.location() && strstr(u.details(), "failed=direct") && strstr(u.details(), "fallback=1"));
    // Even a once-working reader can stop producing reports. Move on to
    // the other readers instead of reopening that same silent endpoint.
    route = Route::SystemHid;
    transfer = Transfer::Invalid;
    now_ms_test += 20;
    assert(!u.poll(r) && !u.connected() && opened == 2 && u.route() == gh::UsbRoute::hid);
    now_ms_test += 550;
    assert(!u.poll(r) && !u.connected() && opened == 0 && strstr(u.details(), "failed=HID"));
    route = Route::Fs;
    transfer = Transfer::Valid;
    now_ms_test += 20;
    assert(u.poll(r) && u.connected() && opened == 2 && u.route() == gh::UsbRoute::fs);
    transfer = Transfer::Failed;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    route = Route::Direct;
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(u.poll(r) && u.connected() && opened == 1);
    transfer = Transfer::Eof;
    assert(!u.poll(r) && !u.connected() && opened == 0);
    transfer = Transfer::Valid;
    now_ms_test += 1000;
    assert(u.poll(r) && u.connected() && opened == 1);
  }
  assert(opened == 0 && !endpoint && uninitializations == 1 && fs_submits == 2);
  uninitializations = fs_submits = 0;
  expected_vid = 0x1430; expected_pid = 0x4748;
  packet_size = 32;
  interface_id = 0;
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
  test_fallbacks();
  // Composite PlayStation instruments have audio on other interfaces.
  // Require the HID interface number and packet size from their descriptor.
  device = Device::Actual;
  interface_id = 3;
  packet_size = 64;
  {
    // A hot swap at the same location must not inherit the failed direct
    // method from the original receiver.
    gh::UsbGuitar reader;
    gh::UsbReport packet;
    expected_vid = 0x0e6f;
    expected_pid = 0x0249;
    route = Route::Direct;
    transfer = Transfer::Again;
    assert(!reader.poll(packet) && reader.location());
    now_ms_test += 550;
    assert(!reader.poll(packet) && !reader.location() && !opened);
    expected_pid = 0x024a;
    now_ms_test += 20;
    transfer = Transfer::Valid;
    assert(reader.poll(packet) && reader.route() == gh::UsbRoute::direct && packet.pid == 0x024a);
  }
  {
    // An unrecognised ID cannot start any of the USB readers. Only the
    // explicit registration scan can record an anonymous descriptor hint.
    gh::UsbGuitar reader;
    gh::UsbReport packet;
    expected_vid = 0x0e6f;
    expected_pid = 0xfedc;
    const int configs = cfg_reads, reads = in_reads, opens = device_opens;
    assert(!reader.poll(packet) && cfg_reads == configs && reader.hints().empty());
    reader.collect_hints(true);
    now_ms_test += 1000;
    assert(!reader.poll(packet) && reader.hints().size() == 1 && !reader.vendor());
    const auto& h = reader.hints().front();
    assert(h.vid == expected_vid && h.pid == expected_pid && h.endpoint == 0x81 &&
           h.interface_id == 3 && h.capacity == 64);
    now_ms_test += 1000;
    assert(!reader.poll(packet) && reader.hints().size() == 1);
    expected_vid = 0xfedc;  // unrelated vendor
    now_ms_test += 1000;
    assert(!reader.poll(packet) && reader.hints().size() == 1);
    assert(cfg_reads == configs + 1 && reads == in_reads && opens == device_opens && !opened);
    reader.collect_hints(false);
    assert(reader.hints().empty());
  }
  for (const uint32_t id : {0x0e6f0249, 0x0e6f024a, 0x36511600, 0x36515600, 0x36511500, 0x36515500,
                            0x36518600, 0x36518610, 0x36518500, 0x36518510, 0x39585600, 0x39585500}) {
    expected_vid = id >> 16;
    expected_pid = id & 65535;
    endpoint_id = expected_vid == 0x3651 ? 0x85 : 0x81;
    test_fallbacks();
    for (Route method : {Route::SystemHid, Route::HidChanged, Route::Fs, Route::Usbd, Route::Denied, Route::Changed}) {
      route = method;
      gh::UsbGuitar guitar;
      gh::UsbReport r;
      const int opens = device_opens;
      const bool ok = guitar.poll(r);
      assert(guitar.vendor() == expected_vid && guitar.product() == expected_pid);
      assert(strstr(guitar.details(), "if=3") && strstr(guitar.details(), "packet=64"));
      if (method == Route::Denied || method == Route::Changed || method == Route::HidChanged) {
        assert(!ok && !guitar.connected() && !opened && !endpoint && !module_ok);
        if (method != Route::Denied) assert(opens == device_opens);
        continue;
      }
      assert(ok && r.size == 64 && guitar.connected() && !guitar.access_denied());
      gh::GuitarState state;
      assert(gh::decode_guitar(r.vid, r.pid, r.data, r.size, state) && state.frets == 11);
      assert(guitar.route() == (method == Route::SystemHid ? gh::UsbRoute::hid : method == Route::Fs ? gh::UsbRoute::fs : gh::UsbRoute::usbd));
    }
    for (const auto chosen : {gh::UsbRoute::fs, gh::UsbRoute::usbd}) {
      route = chosen == gh::UsbRoute::fs ? Route::Fs : Route::Usbd;
      gh::UsbGuitar remembered;
      gh::UsbReport r;
      remembered.prefer(expected_vid, expected_pid, chosen);
      assert(remembered.poll(r) && remembered.route() == chosen);
      assert(strstr(remembered.details(), "direct=skipped"));
    }
    {
      route = Route::SystemHid;
      gh::UsbGuitar different;
      gh::UsbReport r;
      // A setting for a different guitar must not skip the new HID reader.
      different.prefer(0x1430, 0x4748, gh::UsbRoute::usbd);
      assert(different.poll(r) && different.route() == gh::UsbRoute::hid);
    }
    assert(!endpoint && !module_ok && !opened);
  }
  interface_id = 0;
  endpoint_id = 0x81;
  expected_vid = 0x1430;
  expected_pid = 0x474c;
  test_fallbacks();
  expected_vid = 0x12ba;
  expected_pid = 0x0100;
  test_fallbacks();
  for (unsigned capacity : {26, 27, 32, 64}) {
    packet_size = capacity;
    for (Route method : {Route::Direct, Route::SystemHid, Route::Fs, Route::Usbd, Route::Denied}) {
      route = method;
      gh::UsbGuitar guitar;
      gh::UsbReport r;
      transfer = Transfer::Invalid;
      assert(!guitar.poll(r) && !guitar.connected());
      assert(guitar.vendor() == expected_vid && guitar.product() == expected_pid);
      if (capacity < 27 || route == Route::Denied) {
        assert(!opened && !endpoint && !module_ok && !guitar.rejected_length());
        if (capacity >= 27) assert(guitar.access_denied());
        continue;
      }
      assert(guitar.rejected_length() == 26);
      transfer = Transfer::Valid;
      now_ms_test += 8;
      assert(guitar.poll(r) && guitar.connected() && r.size == 27);
      assert(guitar.route() == (route == Route::Direct ? gh::UsbRoute::direct :
             route == Route::SystemHid ? gh::UsbRoute::hid :
             route == Route::Fs ? gh::UsbRoute::fs : gh::UsbRoute::usbd));
      gh::GuitarState state;
      assert(gh::decode_guitar(r.vid, r.pid, r.data, r.size, state));
      assert(state.frets == 3 && state.start && state.down && !state.back && !state.whammy);
    }
    assert(!endpoint && !module_ok && !opened);
  }
  puts("mocked PS5 driver passed");
}

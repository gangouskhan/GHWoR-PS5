// Simulated Xbox 360 receiver bus. Exercise the production descriptor parser,
// direct, USB FS and SceUsbd readers, link tracking, and decoder together.
#include <dev/usb/usb_ioctl.h>
#include <dev/usb/usbdi.h>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <deque>
#include <vector>
#include "gh/guitar.h"
#include "gh/usb.h"

namespace {
using namespace gh;
using Packet = std::vector<uint8_t>;
Packet descriptor() {
  Packet d{9,2,0,0,8,1,0,0xa0,0x82};
  for (uint8_t i = 0; i < 8; ++i) {
    const auto ep = uint8_t(i + 1), in = uint8_t(0x80 | ep);
    d.insert(d.end(), {9,4,i,0,2,0xff,0x5d,uint8_t(0x81 + (i & 1)),0});
    if (i & 1)
      d.insert(d.end(), {12,0x22,0,1,1,in,0,64,1,ep,32,0});
    else
      d.insert(d.end(), {20,0x22,0,1,19,in,29,0,23,1,2,8,19,ep,12,0,12,1,2,8});
    d.insert(d.end(), {7,5,in,3,32,0,1,7,5,ep,3,32,0,8});
  }
  d[2] = uint8_t(d.size());
  d[3] = uint8_t(d.size() >> 8);
  return d;
}
Packet config = descriptor();
Packet link(uint8_t subtype) {
  Packet p(29);
  p[1] = 15; p[3] = 0xf0; p[5] = 0xcc; p[25] = subtype;
  return p;
}
Packet buttons(uint16_t mask) {
  Packet p(29);
  p[1] = 1; p[3] = 0xf0; p[5] = 19;
  p[6] = uint8_t(mask); p[7] = uint8_t(mask >> 8);
  p[14] = 1; p[15] = 0x80; p[16] = 0x34; p[17] = 0x12;
  return p;
}
struct Pipe {
  bool open = false, pending[2]{}, enabled[2]{};
  usb_fs_endpoint* transfers = nullptr;
  int slot = -1;
} pipes[4];
std::deque<Packet> packets[4];
uint64_t ticks = 1000;
uint16_t product = 0x0719;
bool connected = true, read_only = false, entry = false, directory = false;
int handle_count = 0, queries[4]{}, claims = 0, initialized = 0, device_count = 0;
UsbRoute mode;
int fail(int e) { errno = e; return -1; }
int query(unsigned slot, const void* p, size_t n) {
  static const uint8_t expected[12] = {8,0,15,0xc0};
  assert(slot < 4 && n == 12 && !memcmp(expected, p, n));
  ++queries[slot];
  return 12;
}
int dequeue(unsigned slot, void* dst, size_t n) {
  assert(slot < 4 && n == 32);
  if (!connected) return fail(ENODEV);
  if (packets[slot].empty()) return fail(EAGAIN);
  const auto& p = packets[slot].front();
  assert(p.size() <= n);
  int len = int(p.size());
  if (len) memcpy(dst, p.data(), len);
  packets[slot].pop_front();
  return len;
}
int fake_time(int, timespec* t) {
  t->tv_sec = ticks / 1000;
  t->tv_nsec = (ticks % 1000) * 1000000;
  return 0;
}
DIR* fake_dir(const char* path) {
  assert(!directory);
  directory = true;
  entry = connected && !strcmp(path, "/dev");
  return reinterpret_cast<DIR*>(&directory);
}
dirent* fake_entry(DIR*) {
  if (!entry) return nullptr;
  entry = false;
  static dirent item{};
  strcpy(item.d_name, "ugen1.2");
  return &item;
}
int end_dir(DIR*) { directory = false; return 0; }
int fake_open(const char* path, int flags) {
  assert(flags & O_NONBLOCK);
  const int access = flags & O_ACCMODE;
  if (!strcmp(path, "/dev/ugen1.2")) {
    if (access == O_RDONLY && handle_count == 0) { ++handle_count; return 6; }
    if (mode != UsbRoute::fs || (read_only && access == O_RDWR)) return fail(EACCES);
    for (int i = 0; i < 4; ++i) if (!pipes[i].open) {
      pipes[i].open = true;
      ++handle_count;
      return 10 + i;
    }
    assert(false);
  }
  int ep = -1;
  assert(sscanf(path, "/dev/usb/1.2.%d", &ep) == 1 && ep % 2 && ep <= 7);
  if (mode != UsbRoute::direct || (read_only && access == O_WRONLY)) return fail(EACCES);
  ++handle_count;
  return (access == O_WRONLY ? 30 : 20) + ep / 2;
}
int fake_close(int fd) {
  if (fd >= 10 && fd < 14) {
    auto& r = pipes[fd - 10];
    assert(r.open && !r.transfers);
    r = {};
  }
  assert(--handle_count >= 0);
  return 0;
}
ssize_t fake_read(int fd, void* p, size_t n) { return dequeue(fd - 20, p, n); }
ssize_t fake_write(int fd, const void* p, size_t n) { return query(fd - 30, p, n); }
int device_desc(void* arg) {
  if (!connected) return fail(ENODEV);
  auto& d = *static_cast<usb_device_descriptor*>(arg);
  d.bLength = sizeof(d); d.bDescriptorType = 1;
  d.idVendor[0] = 0x5e; d.idVendor[1] = 4;
  d.idProduct[0] = uint8_t(product); d.idProduct[1] = uint8_t(product >> 8);
  return 0;
}
int fake_ioctl(int fd, unsigned long op, void* arg) {
  if (op == USB_GET_DEVICE_DESC) return device_desc(arg);
  if (op == USB_GET_CONFIG) { *static_cast<int*>(arg) = 0; return 0; }
  if (op == USB_GET_FULL_DESC) {
    auto& d = *static_cast<usb_gen_descriptor*>(arg);
    assert(d.ugd_maxlen >= config.size());
    memcpy(d.ugd_data, config.data(), config.size());
    d.ugd_actlen = config.size();
    return 0;
  }
  if (op == USB_SET_RX_SHORT_XFER) return 0;
  assert(fd >= 10 && fd < 14);
  auto& r = pipes[fd - 10];
  assert(r.open);
  switch (op) {
    case USB_FS_INIT: {
      auto& init = *static_cast<usb_fs_init*>(arg);
      assert(init.ep_index_max == (read_only ? 1 : 2));
      r.transfers = init.pEndpoints;
      break;
    }
    case USB_FS_OPEN: {
      const auto& a = *static_cast<usb_fs_open*>(arg);
      assert((a.ep_no & 1) && a.max_bufsize == 32 && a.max_frames == 1);
      if (a.ep_index == 0) {
        assert(a.ep_no >= 0x81 && a.ep_no <= 0x87);
        r.slot = (a.ep_no & 15) / 2;
      } else assert(!read_only && a.ep_index == 1 && a.ep_no == 2 * r.slot + 1);
      r.enabled[a.ep_index] = true;
      break;
    }
    case USB_FS_START: {
      const auto i = static_cast<usb_fs_start*>(arg)->ep_index;
      assert(i < 2 && r.enabled[i] && !r.pending[i]);
      auto& transfer = r.transfers[i];
      if (i) {
        assert(r.pending[0]);
        query(r.slot, *transfer.ppBuffer, *transfer.pLength);
      } else assert(*transfer.pLength == 32);
      r.pending[i] = true;
      break;
    }
    case USB_FS_COMPLETE: {
      auto& done = *static_cast<usb_fs_complete*>(arg);
      if (r.pending[1]) {
        r.pending[1] = false;
        done.ep_index = 1;
        return 0;
      }
      assert(r.pending[0]);
      auto& transfer = r.transfers[0];
      const int n = dequeue(r.slot, *transfer.ppBuffer, *transfer.pLength);
      if (n < 0) return errno == EAGAIN ? fail(EBUSY) : -1;
      transfer.aFrames = n ? 1 : 0;
      *transfer.pLength = n;
      transfer.status = n ? 0 : USB_ERR_TIMEOUT;
      r.pending[0] = false;
      break;
    }
    case USB_FS_STOP: {
      auto i = static_cast<usb_fs_stop*>(arg)->ep_index;
      assert(r.pending[i]); r.pending[i] = false;
      break;
    }
    case USB_FS_CLOSE: {
      auto i = static_cast<usb_fs_close*>(arg)->ep_index;
      assert(r.enabled[i] && !r.pending[i]); r.enabled[i] = false;
      break;
    }
    case USB_FS_UNINIT:
      assert(!r.enabled[0] && !r.enabled[1]);
      r.transfers = nullptr;
      break;
    default: assert(false);
  }
  return 0;
}
} // namespace

extern "C" int sceKernelLoadStartModule(const char*, size_t, const void*, uint32_t, void*, int*) {
  return 5;
}
extern "C" int sceKernelDlsym(int, const char* name, void** out) {
  static void* devices[] = {&connected};
  auto bind = [&](auto fn) { *out = reinterpret_cast<void*>(+fn); return 0; };
  if (!strcmp(name,"sceUsbdInit")) return bind([] { ++initialized; return 0; });
  if (!strcmp(name,"sceUsbdExit")) return bind([] { --initialized; });
  if (!strcmp(name,"sceUsbdGetDeviceList")) return bind([](void*** list) -> long { *list = devices; return 1; });
  if (!strcmp(name,"sceUsbdFreeDeviceList")) return bind([](void**, int) {});
  if (!strcmp(name,"sceUsbdGetDeviceDescriptor")) return bind([](void*, void* p) { return device_desc(p); });
  if (!strcmp(name,"sceUsbdGetBusNumber")) return bind([](void*) { return uint8_t(1); });
  if (!strcmp(name,"sceUsbdGetDeviceAddress")) return bind([](void*) { return uint8_t(2); });
  if (!strcmp(name,"sceUsbdOpen")) return bind([](void* d, void** h) {
    if (mode != UsbRoute::usbd) return -3;
    ++device_count; *h = d; return 0;
  });
  if (!strcmp(name,"sceUsbdClose")) return bind([](void*) { --device_count; });
  if (!strcmp(name,"sceUsbdClaimInterface")) return bind([](void*, int i) {
    assert(i >= 0 && i <= 6 && i % 2 == 0 && !(claims & (1 << i)));
    claims |= 1 << i; return 0;
  });
  if (!strcmp(name,"sceUsbdReleaseInterface")) return bind([](void*, int i) {
    assert(claims & (1 << i)); claims &= ~(1 << i); return 0;
  });
  if (!strcmp(name,"sceUsbdInterruptTransfer"))
    return bind([](void*, uint8_t ep, uint8_t* p, int n, int* got, unsigned ms) {
      int i = (ep & 15) - 1;
      assert(i >= 0 && i <= 6 && i % 2 == 0 && (claims & (1 << i)));
      if (ep & 0x80) {
        assert(ms == 2);
        *got = dequeue(i / 2, p, n);
        return *got < 0 ? (errno == EAGAIN ? -7 : -4) : 0;
      }
      *got = query(i / 2, p, n);
      return 0;
    });
  assert(false);
  return -1;
}
#define clock_gettime fake_time
#define opendir fake_dir
#define readdir fake_entry
#define closedir end_dir
#define open fake_open
#define close fake_close
#define read fake_read
#define write fake_write
#define ioctl fake_ioctl
#include "../src/usb_ps5.cpp"
#undef clock_gettime
#undef opendir
#undef readdir
#undef closedir
#undef open
#undef close
#undef read
#undef write
#undef ioctl

namespace {
void clean() {
  assert(!handle_count && !directory && !claims && !initialized && !device_count);
  for (auto& n : queries) n = 0;
  for (auto& q : packets) q.clear();
}
void scenario() {
  UsbGuitar usb;
  UsbReport out;
  GuitarState state;
  auto poll = [&] { ++ticks; return usb.poll(out); };
  auto event = [&] {
    for (int n = 0; n < 8; ++n) if (poll()) {
      assert(decode_guitar(out.vid, out.pid, out.data, out.size, state, out.subtype));
      return true;
    }
    return false;
  };
  // A connected controller, a drum kit, unknown inputs with guitar-like
  // buttons and a truncated link must not register as a guitar.
  packets[0] = {{8,128}, link(1), buttons(0x3002)};
  packets[1] = {{8,128}, buttons(0x3002), {0,15,0,240,0,204}};
  packets[2] = {{8,128}, link(8), buttons(0x3002)};
  packets[3] = {{8,0}};
  assert(!event() && !usb.connected() && usb.location() == 0x102);
  for (int n : queries) assert(n == (read_only ? 0 : 1));
  auto bad = link(7); bad[5] = 0;
  packets[1] = {bad, buttons(0x3002)};
  assert(!event());
  packets[1] = {link(0x87), buttons(0x3002), buttons(0x1101)};
  assert(event() && !state.frets && !state.down && state.whammy == -32768);
  assert(usb.route() == mode && out.channel == 2 && out.subtype == 7 && usb.connected());
  assert(strstr(usb.status(), "slot=2 subtype=7") && strstr(usb.details(), "s1="));
  assert(event() && state.frets == 3 && state.down && !state.up);
  assert(state.whammy == -32767 && state.tilt == 0x1234 && state.xusb_axes);
  assert(event() && state.frets == 17 && !state.down && state.up);
  ticks += 12000;  // A long hold must survive both FS timeouts and silence.
  if (mode == UsbRoute::fs) packets[1].push_back({});
  assert(!event() && usb.connected());
  usb.request_snapshot();
  assert(event() && state.up && state.frets == 17);
  assert(!event());
  packets[1] = {{8,64}, buttons(0x3002), {8,128}, link(1), buttons(0x3002)};
  assert(!event() && !usb.connected());
  // A new guitar in another slot gets no stale notes or identity.
  packets[3] = {{8,128}, link(6), buttons(0x8001)};
  assert(event() && out.channel == 4 && out.subtype == 6 && !state.frets);
  assert(event() && state.frets == 4 && state.up);
  packets[3] = {link(1), buttons(0x8001)};
  assert(!event() && !usb.connected());
  packets[0] = {link(11), buttons(0x4002)};
  assert(event() && out.channel == 1 && out.subtype == 11);
  assert(event() && state.frets == 8 && state.down);
  connected = false;
  ticks += 2000;
  assert(!event() && !usb.connected() && !usb.location());
  connected = true;
  ticks += 2000;
  packets[2] = {link(7)};
  assert(event() && out.channel == 3 && out.subtype == 7 && state.frets == 0);
}
} // namespace

int main() {
  assert(config.size() == 321 && usb_detail::radio_endpoints(config.data(), config.size()));
  for (size_t n = 0; n < config.size(); ++n)
    assert(!usb_detail::radio_endpoints(config.data(), n));
  for (auto pos : {4,9,11,12,13,14,15,16,38,40,41,42,47,48,49,316}) {
    auto bad = config; bad[pos] ^= 1;
    assert(!usb_detail::radio_endpoints(bad.data(), bad.size()));
  }
  {
    UsbGuitar usb; UsbReport report;
    config[16] = 0x82;
    assert(!usb.poll(report) && !usb.location() && !queries[0]);
    config = descriptor();
  }
  clean();
  GuitarState s;
  auto b = buttons(0x3002);
  const auto accept = [&](uint8_t subtype) {
    return decode_guitar(0x045e, 0x0719, b.data(), b.size(), s, subtype);
  };
  assert(!accept(0) && !accept(1) && !accept(8) && accept(7));
  for (size_t n = 0; n < 24; ++n)
    assert(!decode_guitar(0x045e, 0x0719, b.data(), n, s, 7));
  b[1] = 3; b[5] = 20;
  assert(accept(6) && s.frets == 3 && s.down);
  b[1] = 5; assert(!accept(7));
  b[1] = 1; b[5] = 12; assert(!accept(7));
  for (auto pid : {0x0719, 0x0291}) {
    product = pid;
    for (auto route : {UsbRoute::direct, UsbRoute::fs, UsbRoute::usbd}) {
      mode = route;
      for (bool passive : {false, true}) {
        if (passive && mode == UsbRoute::usbd) continue;
        read_only = passive;
        scenario();
        clean();
      }
    }
  }
  // The presence bit alone is not an identity. Ask once more if an
  // already-paired receiver misses its first link report.
  {
    mode = UsbRoute::fs;
    read_only = false;
    UsbGuitar usb;
    usb.prefer(0x045e, product, UsbRoute::fs);
    UsbReport report;
    packets[0] = {{8,128}};
    assert(!usb.poll(report) && !usb.poll(report) && queries[0] == 1);
    ticks += 310;
    assert(!usb.poll(report) && queries[0] == 2);
    ticks += 1000;
    packets[0] = {link(6)};
    assert(usb.poll(report) && report.subtype == 6 && queries[0] == 2);
    packets[0] = {{0,15}, buttons(0x1002)};
    assert(!usb.poll(report) && !usb.connected());
    assert(!usb.poll(report) && !usb.connected());
  }
  clean();
  // A reader that opens but never receives any response yields to the
  // next compatible reader. The fallback must handle a pre-paired guitar.
  {
    mode = UsbRoute::fs;
    UsbGuitar usb;
    UsbReport report;
    assert(!usb.poll(report));
    assert(!usb.poll(report));
    ticks += 700;
    mode = UsbRoute::direct;
    assert(!usb.poll(report));
    packets[0] = {link(7)};
    assert(usb.poll(report) && usb.connected() && usb.route() == UsbRoute::direct);
  }
  clean();
}

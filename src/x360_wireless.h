// Private to usb_ps5.cpp. The four controller interfaces on an Xbox 360
// receiver are independent of both the four audio interfaces and PS5 users.
#pragma once

#include "usb_input.h"

namespace gh {
namespace usb_detail {

// Validate the full active configuration before opening any radio pipe.
// Each controller has a matched interrupt pair. Odd interfaces are audio.
inline bool radio_endpoints(const uint8_t* config, size_t length) noexcept {
  if (!config || length < 9 || config[0] != 9 || config[1] != 2 ||
      length != size_t(config[2] | config[3] << 8) || config[4] != 8 || !config[5]) return false;
  unsigned interfaces = 0, inputs = 0, outputs = 0;
  int id = -1;
  for (size_t i = 9; i < length;) {
    const auto* d = config + i;
    if (d[0] < 2 || d[0] > length - i) return false;
    if (d[1] == 4) {
      if (d[0] < 9 || d[2] >= 8) return false;
      id = d[3] ? -1 : d[2];
      if (id >= 0) {
        if (interfaces & (1u << id)) return false;
        interfaces |= 1u << id;
        if (!(id & 1) && (d[4] != 2 || d[5] != 0xff || d[6] != 0x5d || d[7] != 0x81))
          return false;
      }
    } else if (d[1] == 5 && id >= 0) {
      if (d[0] < 7) return false;
      if (id & 1) {
        if (d[2] & 1) return false; // audio must never alias a controller endpoint
      } else {
        if ((d[2] & 0x7f) != id + 1 || (d[3] & 3) != 3 ||
            d[4] != 32 || d[5] != 0 || !d[6]) return false;
        auto& mask = (d[2] & 0x80) ? inputs : outputs;
        if (mask & (1u << id)) return false;
        mask |= 1u << id;
      }
    }
    i += d[0];
  }
  return interfaces == 0xff && inputs == 0x55 && outputs == 0x55;
}

}  // namespace usb_detail

// One physical receiver owns one game guitar. Watch all four channels until
// the first guitar identifies itself, then keep that channel until unlink.
// Xbox controllers send state changes, so silence is not a disconnection.
class WirelessReceiver {
  static constexpr unsigned route_mask = (1u << unsigned(UsbRoute::direct)) |
      (1u << unsigned(UsbRoute::fs)) | (1u << unsigned(UsbRoute::usbd));
  struct Radio {
    int direct = -1;
    UsbInput* reader = nullptr;
    UsbRoute route = UsbRoute::fs;
    uint8_t tried = 0, subtype = 0;
    bool responded = false, present = false, queried = false, input_seen = false;
    uint64_t ask_again = 0;
    uint64_t deadline = 0;
    int error = 0;
    ~Radio() { release(); }
    void release() {
      delete reader;
      reader = nullptr;
      if (direct >= 0) close(direct);
      direct = -1;
      responded = present = queried = input_seen = false;
      ask_again = 0;
      subtype = 0;
    }
    bool opened() const { return direct >= 0 || reader; }
    int receive(uint8_t* bytes) {
      if (reader) return reader->receive(bytes);
      const auto n = read(direct, bytes, 32);
      return n < 0 ? -errno : int(n);
    }
  } radio_[4];
  int control_, active_ = -1;
  uint16_t vid_, pid_;
  unsigned bus_, address_;
  char path_[48]{};
  UsbRoute first_;
  uint64_t verify_ = 0;
  bool changed_ = false, dirty_ = true;
  UsbReport last_{};

  bool present() const {
    uint16_t v, p;
    return usb_detail::identify(control_, v, p) && v == vid_ && p == pid_;
  }
  bool query(unsigned channel) {
    auto& r = radio_[channel];
    if (r.reader) return r.reader->query_receiver();
    char node[48];
    snprintf(node, sizeof(node), "/dev/usb/%u.%u.%u", bus_, address_, 2 * channel + 1);
    const int output = open(node, O_WRONLY | O_NONBLOCK);
    if (output < 0) return false;
    changed_ = !present();
    const auto& request = UsbInput::status_request;
    const bool sent = !changed_ && write(output, request, sizeof(request)) == sizeof(request);
    close(output);
    return sent;
  }
  bool acquire(unsigned channel, uint64_t now) {
    dirty_ = true;
    auto& r = radio_[channel];
    const auto iface = static_cast<uint8_t>(2 * channel);
    const usb_detail::InputEndpoint in{iface, uint8_t(0x81 + iface), 32, iface};
    // FS can queue the input before querying an already paired controller.
    // Use the saved method first, then try each remaining method once.
    for (auto method : {first_, UsbRoute::fs, UsbRoute::direct, UsbRoute::usbd}) {
      const auto bit = uint8_t(1u << unsigned(method));
      if (method == UsbRoute::hid || (r.tried & bit)) continue;
      r.tried |= bit;
      r.route = method;
      if (method == UsbRoute::direct) {
        char node[48];
        snprintf(node, sizeof(node), "/dev/usb/%u.%u.%u", bus_, address_, unsigned(iface + 1));
        r.direct = open(node, O_RDONLY | O_NONBLOCK);
        if (r.direct < 0) { r.error = errno; continue; }
        if (!present()) { changed_ = true; return false; }
        int short_ok = 1;
        ioctl(r.direct, USB_SET_RX_SHORT_XFER, &short_ok);
      } else {
        usb_detail::Attempts attempts;
        r.reader = new (std::nothrow) UsbInput(vid_, pid_, in);
        if (!r.reader) { r.error = ENOMEM; return false; }
        if (!r.reader->begin(method, control_, path_, bus_, address_, attempts)) {
          r.error = errno ? errno : EIO;
          changed_ = r.reader->replaced();
          r.release();
          if (changed_) return false;
          continue;
        }
      }
      r.queried = query(channel);
      if (changed_) return false;
      r.deadline = now + 650;
      return true;
    }
    return false;
  }

  // Only a valid link packet establishes a subtype. A state packet from a
  // gamepad can be byte-for-byte identical to a chord, even including strum.
  int consume(unsigned channel, const uint8_t* p, int n, UsbReport& out, uint64_t now) {
    auto& r = radio_[channel];
    if (n == 2 && p[0] == 8) {
      dirty_ = true;
      r.responded = true;
      const bool linked = (p[1] & 0x80) != 0;
      if (linked && !r.present && r.queried) r.ask_again = now + 300;
      r.present = linked;
      if (!linked) {
        r.input_seen = false;
        r.subtype = 0;
        r.ask_again = 0;
      }
    } else if (n >= 2 && !p[0] && p[1] == 0x0f) {
      // A replacement can reuse the channel. Even a short link report
      // invalidates the previous identity until a complete one arrives.
      const bool valid = (n == 29 || n == 32) && !p[2] && p[3] == 0xf0 && !p[4] && p[5] == 0xcc;
      dirty_ = true;
      r.responded = true;
      r.present = valid;
      r.ask_again = 0;
      r.input_seen = false;
      r.subtype = valid ? p[25] & 0x7f : 0;
    } else {
      if (n >= 2 && p[0] == 0 && (p[1] == 1 || p[1] == 3) && !r.input_seen) {
        // Diagnostics can distinguish input without identity from a silent
        // receiver. Never infer guitar type from these button bits.
        dirty_ = true;
        r.input_seen = true;
        if (!r.subtype && r.queried && !r.present) r.ask_again = now + 300;
      }
      if (active_ != int(channel)) return 0;
      GuitarState sample;
      if (!decode_guitar(vid_, pid_, p, n, sample, r.subtype)) return 0;
      memcpy(last_.data, p, n);
      last_.size = n;
      out = last_;
      return 1;
    }
    if (active_ == int(channel) && (!r.present || r.subtype != last_.subtype)) {
      // Expose one disconnected poll before considering another controller.
      active_ = -1;
      last_ = {};
      return -1;
    }
    return 0;
  }
  bool select_link(UsbReport& out) {
    if (active_ >= 0) return false;
    for (int i = 0; i < 4; ++i) {
      const auto& r = radio_[i];
      if (!r.present || !guitar_subtype(r.subtype)) continue;
      active_ = i;
      dirty_ = true;
      // Publish a released level on link so that a silent, already paired
      // guitar is enumerated. No button edges or motion are inferred.
      last_ = {};
      last_.vid = vid_;
      last_.pid = pid_;
      last_.channel = uint8_t(i + 1);
      last_.subtype = r.subtype;
      last_.size = 29;
      last_.data[1] = 1;
      last_.data[3] = 0xf0;
      last_.data[5] = 19;
      last_.data[15] = 0x80;
      out = last_;
      return true;
    }
    return false;
  }

 public:
  WirelessReceiver(int control, uint16_t vid, uint16_t pid, const char* path,
                   unsigned bus, unsigned address, UsbRoute first)
      : control_(control), vid_(vid), pid_(pid), bus_(bus), address_(address), first_(first) {
    snprintf(path_, sizeof(path_), "%s", path);
  }
  bool begin(uint64_t now) {
    verify_ = now + 1000;
    bool any = false;
    for (unsigned i = 0; i < 4 && !changed_; ++i) any |= acquire(i, now);
    return any && !changed_;
  }
  bool connected() const { return active_ >= 0; }
  UsbRoute route() const { return connected() ? radio_[active_].route : first_; }
  void describe(char (&status)[80], char (&details)[224]) {
    if (!dirty_) return;
    dirty_ = false;
    if (connected())
      snprintf(status, sizeof(status), "Xbox 360 guitar slot=%u subtype=%u", last_.channel, last_.subtype);
    else
      snprintf(status, sizeof(status), "Waiting for Xbox 360 guitar link");
    size_t used = 0;
    for (unsigned i = 0; i < 4; ++i) {
      const auto& r = radio_[i];
      const char* via = !r.opened() ? "closed" : r.route == UsbRoute::direct ? "direct" :
                        r.route == UsbRoute::fs ? "FS" : "USBD";
      used += snprintf(details + used, sizeof(details) - used,
                       "%ss%u=%s q=%d link=%d type=%u in=%d err=%d", i ? " " : "",
                       i + 1, via, int(r.queried), int(r.present), r.subtype, int(r.input_seen), r.error);
      if (used >= sizeof(details)) break;
    }
  }

  // -1 means the receiver itself needs rediscovery. A radio unlink keeps
  // the USB handles open to catch the next link on any controller slot.
  int next(uint64_t now, bool snapshot, UsbReport& out) {
    const bool check = now >= verify_;
    if (check) {
      if (!present()) return -1;
      verify_ = now + 1000;
    }
    if (select_link(out)) return 1;
    bool any = false;
    for (int i = 0; i < 4; ++i) {
      if (active_ >= 0 && active_ != i) continue;
      auto& r = radio_[i];
      if (!r.opened() && check) {
        r.tried = 0;
        acquire(i, now);
        if (changed_) return -1;
      }
      if (!r.opened()) continue;
      if (r.ask_again && now >= r.ask_again) {
        // Some pre-paired receivers initially give only a presence bit.
        // Ask once more for identity, never query continuously during play.
        r.ask_again = 0;
        query(i);
        if (changed_) return -1;
      }
      uint8_t bytes[32]{};
      const int n = r.receive(bytes);
      if (n > 0 && n <= 32) {
        const int event = consume(i, bytes, n, out, now);
        if (event) return event > 0 ? 1 : 0;
        if (select_link(out)) return 1;
      } else if (n != -EAGAIN && n != -EWOULDBLOCK && n != -EINTR) {
        if (n == -ENODEV || n == -ENXIO || !present()) return -1;
        r.error = n < 0 ? -n : EIO;
        r.release();
        if (active_ == i) {
          active_ = -1;
          last_ = {};
        }
        acquire(i, now);
      } else if (!r.responded && now >= r.deadline && r.tried != route_mask) {
        // A successful open with no traffic may be the wrong reader.
        // If alternate readers fail, retain the original for passive links.
        const auto original = r.route;
        r.release();
        if (!acquire(i, now) && !changed_) {
          r.tried &= ~uint8_t(1u << unsigned(original));
          acquire(i, now);
        }
      }
      if (changed_) return -1;
      any |= r.opened();
    }
    if (!any) return -1;
    if (snapshot && connected()) { out = last_; return 1; }
    return 0;
  }
};
}  // namespace gh

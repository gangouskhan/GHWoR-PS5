#include "gh/version.h"
#include "gh/live_guitar.h"
#include "gh/install_screen.h"
#include "gh/profile.h"
#include "ps5_instrument.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string_view>

namespace gh::guitar {
namespace {
uint64_t now_ms() { return sceKernelGetProcessTime() / 1000; }
constexpr uint32_t options = 8, cross = 0x4000, triangle = 0x1000, circle = 0x2000;
constexpr int usb_index = kPadSources;
std::atomic<int> reserved_user{-1};

// The report is separate from general logs, which can include user or disc
// names. All arguments here are diagnostic constants, IDs and counters.
struct Report {
  FILE* file = nullptr;
  int remaining = 0, launch_user = -1;
  const char* role(int user) const {
    return user <= 0 ? "unassigned" : user == launch_user ? "launch" : "other";
  }
  bool finishing = false;
  uint64_t start = 0;
  ~Report() { close(); }
  void close() {
    if (file) std::fclose(file);
    file = nullptr;
  }
  void begin(bool automatic) {
    close();
#ifndef GH_GUITAR_TEST
    constexpr auto root = "/data/ghwor/logs/";
#else
    const auto root = "./";
#endif
    const std::string file_name = std::string(root) +
        (automatic ? "guitar-reconnect.log" : "guitar-registration.log");
    if (!automatic) {
      const auto previous = std::string(root) + "guitar-registration-previous.log";
      std::rename(file_name.c_str(), previous.c_str());
    }
    file = std::fopen(file_name.c_str(), "wb");
    start = now_ms();
    remaining = 112;
    finishing = false;
    line("GHWoR PS5 " GHWOR_PS5_VERSION " | %s | times in ms", automatic ? "reconnect" : "registration");
  }
  template<class... Args> void line(const char* fmt, Args... args) {
    if (!file || remaining <= 0) return;
    // Repeated device changes can be noisy. Always leave room for the
    // summaries of all nine possible sources, the result and gameplay.
    if (!finishing && remaining <= 32) return;
    --remaining;
    char buf[384];
    if constexpr (sizeof...(args)) std::snprintf(buf, sizeof(buf), fmt, args...);
    else std::snprintf(buf, sizeof(buf), "%s", fmt);
    std::fprintf(file, "%llu %s\n", (unsigned long long)(now_ms() - start), buf);
    std::fflush(file);
  }
};

// Guitar preferences follow the console. Saves and game settings still use
// the launch profile. Only migrate a single unambiguous legacy assignment.
// Never select a winner using filesystem traversal order or the launch user.
Config shared_config(const std::filesystem::path& root, Report& log) {
  namespace fs = std::filesystem;
  std::error_code error;
  const auto target = root / "guitar.cfg";
  if (fs::exists(target, error)) {
    auto cfg = load(root);
    if (cfg.method == Method::none) log.line("shared config invalid, register again");
    return cfg;
  }
  if (error) return {};
  if (fs::exists(root / ".guitar-offered", error) || error) return {};
  Config found{};
  unsigned count = 0;
  for (fs::directory_iterator it(root / "profiles", error), end; !error && it != end; it.increment(error)) {
    const auto& dir = it->path();
    const auto key = dir.filename().string();
    if (key.size() != 8 || key.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos)
      continue;
    if (++count > 64) {
      log.line("profile scan limit, register again");
      return {};
    }
    const auto entry = it->symlink_status(error);
    if (error) break;
    if (!fs::is_directory(entry)) continue;
    auto status = fs::symlink_status(dir / "guitar.cfg", error);
    if (error == std::errc::no_such_file_or_directory) error.clear();
    if (error) break;
    if (!fs::is_regular_file(status)) continue;
    const auto old = load(dir);
    if (old.method == Method::none) continue;
    if (old.method == Method::buttons && !old.button_user) {
      log.line("legacy unassigned buttons ignored, register again");
      continue;
    }
    if (found.method != Method::none && !(old == found)) {
      log.line("conflicting profile registrations, register again");
      return {};
    }
    found = old;
  }
  if (error) {
    log.line("profile scan incomplete, register again");
    return {};
  }
  if (found.method != Method::none)
    log.line("migration from profile method=%s stored=%d", method_name(found.method), int(save(root, found)));
  return found;
}

struct Session {
  Config config{};
  std::unique_ptr<Pads> pads;
  std::unique_ptr<UsbGuitar> usb;
  int selected = -1, pad_user = -1;
  uint16_t receiver = 0;
  bool connected = false, reconnect = false, await_release = false, allow_buttons = false;
  uint64_t retry = 0;
  Report report;
  void clear() {
    reserved_user.store(-1);
    pads.reset();
    usb.reset();
    report.close();
    selected = pad_user = -1;
    receiver = 0;
    connected = reconnect = await_release = allow_buttons = false;
    retry = 0;
    config = {};
  }
};
Session& current() {
  static Session session;
  return session;
}

struct Candidate {
  Check check{};
  int user = -1;
  uint8_t generation = 0, channel = 0, subtype = 0;
  uint16_t location = 0, vid = 0, pid = 0;
  Method method = Method::none;
  bool connected = false;
  int last_class = -2;
  uint64_t timestamp = 0, max_gap_us = 0, total_us = 0;
  unsigned fresh = 0, intervals = 0;
  uint8_t seen_frets = 0, seen_solo = 0, unmatched_frets = 0;
  bool seen_up = false, seen_down = false;
  void timing(uint64_t stamp) {
    if (!stamp || stamp == timestamp) return;
    ++fresh;
    if (timestamp && stamp > timestamp) {
      const uint64_t gap = stamp - timestamp;
      max_gap_us = std::max(max_gap_us, gap);
      total_us += gap;
      ++intervals;
    }
    timestamp = stamp;
  }
  void reset() { *this = {}; }
  void sample(const GuitarState& state, uint64_t ms, Report& log, int index) {
    const Step before = check.step;
    const unsigned frets = state.frets | state.solo_frets;
    seen_frets |= state.frets;
    seen_solo |= state.solo_frets;
    seen_up |= state.up;
    seen_down |= state.down;
    // Count only isolated fret presses while the requested fret is pending.
    // A partial chord or a held previous control is not a mismapping.
    if (before <= Step::orange && check.released && !state.up && !state.down &&
        frets && !(frets & (frets - 1)) && frets != (1u << unsigned(before)))
      unmatched_frets |= frets;
    check.sample(state, ms);
    if (check.step != before) {
      log.line("source=%d method=%s passed=%s samples=%u", index, method_name(method),
               instruction(before), check.reports);
      unmatched_frets = 0;
    }
  }
  void controls(Report& log, int index) const {
    if (!check.reports) return;
    // Named colors make a stalled step useful without storing button events.
    char observed[] = "-----", solo[] = "-----", other[] = "-----";
    for (int i = 0; i < 5; ++i) {
      if ((seen_frets >> i) & 1) observed[i] = "GRYBO"[i];
      if ((seen_solo >> i) & 1) solo[i] = "GRYBO"[i];
      if ((unmatched_frets >> i) & 1) other[i] = "GRYBO"[i];
    }
    log.line("source=%d step=%s frets_seen=%s solo_seen=%s strum_up=%d strum_down=%d "
             "other_frets_at_step=%s", index, instruction(check.step), observed, solo,
             int(seen_up), int(seen_down), other);
  }
  int score() const {
    if (!connected || !check.reports) return -1;
    // Prefer full reports when the same instrument also sends button flags.
    return int(std::min(check.step, Step::bar)) * 8 +
           (method == Method::buttons ? 1 : method == Method::instrument ? 2 : 3);
  }
};

// Only during setup. 12ba:0100 is shared by several P3 guitars and
// adapters, so record the ranges seen on this run, never entire packets.
struct P3Report {
  uint16_t vid = 0, pid = 0;
  size_t rejected = 0;
  unsigned valid = 0, buttons = 0;
  int bar_min = 255, bar_max = 0, x_min = 65535, x_max = 0;
  bool r1 = false;

  void identify(uint16_t vendor, uint16_t product, Report& log) {
    if (vendor == vid && product == pid) return;
    *this = {};
    vid = vendor;
    pid = product;
    log.line("P3 %04x:%04x detected expected_bytes=%zu", vid, pid, kP3ReportSize);
  }
  void observe(const UsbReport& packet, Report& log) {
    if (packet.size != kP3ReportSize || !is_p3_guitar(packet.vid, packet.pid)) return;
    identify(packet.vid, packet.pid, log);
    ++valid;
    const auto* b = packet.data;
    const int bar = b[5], x = b[19] | (b[20] << 8);
    bar_min = std::min(bar_min, bar);
    bar_max = std::max(bar_max, bar);
    x_min = std::min(x_min, x);
    x_max = std::max(x_max, x);
    buttons |= b[1] & 0x0f;
    r1 |= (b[0] & 0x20) != 0;
  }
  void status(const UsbGuitar& usb, Report& log) {
    if (!is_p3_guitar(usb.vendor(), usb.product())) return;
    identify(usb.vendor(), usb.product(), log);
    if (usb.rejected_length() && rejected != usb.rejected_length()) {
      rejected = usb.rejected_length();
      log.line("P3 rejected_bytes=%zu", rejected);
    }
  }
  void summary(Report& log) const {
    if (!vid) return;
    log.line("P3 %04x:%04x valid_reports=%u last_rejected_bytes=%zu", vid, pid, valid, rejected);
    if (valid)
      log.line("P3 whammy_raw=%d..%d accel_x=%d..%d %s=%d "
               "start_seen=%d select_seen=%d other_menu_bits=%x", bar_min, bar_max, x_min, x_max,
               vid == 0x1430 ? "pedal" : "tilt_flag", int(r1), int(bool(buttons & 2)),
               int(bool(buttons & 1)), buttons & 0x0c);
  }
};

struct Discovery {
  std::array<Candidate, usb_index + 1> inputs{};
  P3Report p3;
  char previous[320]{};
  int leader = -1;
  size_t hints_logged = 0;
  unsigned users = 0, loops = 0;
  uint64_t total_usb_us = 0, max_usb_us = 0;
  int open_error = 0, read_error = 0, special_error = 0;

  void read(Pads& pads, UsbGuitar& usb, Report& log, uint64_t ms) {
    users = 0;
    if (open_error != pads.open_error || read_error != pads.read_error) {
      open_error = pads.open_error;
      read_error = pads.read_error;
      log.line("pad open_error=%d read_error=%d", open_error, read_error);
    }
    if (special_error != pads.special_error) {
      special_error = pads.special_error;
      log.line("instrument port open_error=%d", special_error);
    }
    for (int i = 0; i < usb_index; ++i) {
      Pad& pad = pads.pad[i];
      auto& c = inputs[i];
      if (!pad.connected) {
        if (c.connected) {
          c.controls(log, i);
          log.line("source=%d disconnected rc=%d", i, pad.read_rc);
        }
        c.reset();
        continue;
      }
      ++users;
      if (pad.intercepted) continue;
      if (c.user != pad.user || c.generation != pad.generation) {
        c.reset();
        c.user = pad.user;
        c.generation = pad.generation;
      }
      const auto method = pad.instrument ? Method::instrument : Method::buttons;
      if (!c.connected || c.last_class != pad.pad_class || c.method != method) {
        log.line("source=%d port=%d pad info_rc=%d class=%d parse_rc=%d parsed_class=%d valid_guitar=%d user=%s",
                 i, pad.port, pad.info_rc, pad.pad_class, pad.parse_rc, pad.parsed_class, int(pad.instrument),
                 log.role(pad.user));
        c.last_class = pad.pad_class;
      }
      c.connected = true;
      c.method = method;
      c.timing(pad.sample_time);
      c.sample(pad.sample, ms, log, i);
    }
    auto& c = inputs[usb_index];
    const uint64_t before = sceKernelGetProcessTime();
    UsbReport packet;
    for (int burst = 0; burst < 32 && usb.poll(packet); ++burst) {
      GuitarState sample;
      if (!decode_guitar(packet.vid, packet.pid, packet.data, packet.size, sample, packet.subtype)) continue;
      p3.observe(packet, log);
      if (c.location != usb.location() || c.vid != packet.vid || c.pid != packet.pid ||
          c.channel != packet.channel || c.subtype != packet.subtype) c.reset();
      c.channel = packet.channel;
      c.subtype = packet.subtype;
      c.connected = true;
      c.location = usb.location();
      c.vid = packet.vid;
      c.pid = packet.pid;
      c.method = method_for(usb.route());
      c.sample(sample, ms, log, usb_index);
    }
    const uint64_t elapsed = sceKernelGetProcessTime() - before;
    const auto hints = usb.hints();
    while (hints_logged < hints.size()) {
      const auto& h = hints[hints_logged++];
      log.line("unrecognised HID %04x:%04x if=%u ep=%02x capacity=%u input=unopened",
               h.vid, h.pid, h.interface_id, h.endpoint, h.capacity);
    }
    p3.status(usb, log);
    ++loops;
    total_usb_us += elapsed;
    max_usb_us = std::max(max_usb_us, elapsed);
    if (!usb.connected()) {
      if (c.connected) c.controls(log, usb_index);
      c.reset();
    }
    char line[320];
    std::snprintf(line, sizeof(line), "source=%d USB %04x:%04x %.75s %.201s",
                  usb_index, usb.vendor(), usb.product(), usb.status(), usb.details());
    if (std::strcmp(line, previous)) {
      log.line("%s", line);
      std::strcpy(previous, line);
    }
    // A native button event can arrive a few milliseconds before the
    // matching full report. Let both finish the chord before preferring
    // the full input. Keep the selection stable through motion and review.
    if (leader >= 0 && inputs[leader].connected && inputs[leader].check.playable() &&
        (inputs[leader].method != Method::buttons || inputs[leader].check.step == Step::review)) return;
    leader = -1;
    for (int i = 0; i <= usb_index; ++i) {
      if (inputs[i].score() < 0) continue;
      if (leader < 0 || inputs[i].score() > inputs[leader].score()) leader = i;
    }
  }

  int resume(const Config& cfg, const UsbGuitar& reader, const Pads& pads) const {
    const auto& usb = inputs[usb_index];
    if (cfg.method == Method::buttons) {
      if (usb.connected && is_x360_receiver(usb.vid, usb.pid)) return usb_index;
      if (!cfg.button_user) return -1;
      for (int i = 0; i < usb_index; ++i) {
        const auto& p = pads.pad[i];
        // A signed-in player can have an open port before a mapped guitar
        // wakes. Only retain the exact port verified during registration.
        if (p.user == cfg.button_user && (p.port == kInstrumentPort) == cfg.special_port) return i;
      }
      return -1;
    }
    if (!cfg.native()) {
      if (usb.connected)
        return usb.vid == cfg.vid && usb.pid == cfg.pid ? usb_index : -1;
      // The PS5 may already be supplying this guitar through its controller
      // service. Require the saved receiver to be present and a single
      // verified instrument. An ordinary DualSense is never enough.
      if (is_xbox_guitar(cfg.vid, cfg.pid) || cfg.vid != reader.vendor() ||
          cfg.pid != reader.product()) return -1;
    }
    int instrument = -1;
    for (int i = 0; i < usb_index; ++i) {
      const auto& c = inputs[i];
      if (!c.connected || pads.pad[i].intercepted) continue;
      if (c.method == Method::instrument)
        instrument = instrument == -1 ? i : -2;
    }
    // A saved instrument must still supply a verified guitar report.
    if (cfg.method == Method::instrument && instrument == -1 && usb.connected &&
        !is_xbox_guitar(usb.vid, usb.pid))
      return usb_index;
    return instrument >= 0 ? instrument : -1;
  }

  void summarize(Report& log, bool final = true) const {
    log.finishing = final;
    p3.summary(log);
    log.line("setup loops=%u usb_poll_mean_us=%llu usb_poll_max_us=%llu", loops,
             (unsigned long long)(total_usb_us / std::max(1u, loops)), (unsigned long long)max_usb_us);
    for (int i = 0; i <= usb_index; ++i) {
      const auto& c = inputs[i];
      if (!c.connected) continue;
      c.controls(log, i);
      if (i < usb_index)
        log.line("source=%d new_pad_timestamps=%u observed_mean_gap_us=%llu observed_max_gap_us=%llu",
                 i, c.fresh, (unsigned long long)(c.total_us / std::max(1u, c.intervals)),
                 (unsigned long long)c.max_gap_us);
      const auto& a = c.check;
      log.line("source=%d method=%s step=%u samples=%u largest_poll_gap_ms=%llu "
               "whammy=%d range=%d tilt=%d range=%d star_button=%d pause=%d solo=%d",
               i, method_name(c.method), unsigned(a.step), a.reports,
               (unsigned long long)a.largest_gap, int(a.bar), a.bar_peak - a.bar_rest,
               int(a.tilt), a.tilt_peak - a.tilt_rest, int(a.power), int(a.start), int(a.solo));
    }
  }
};

void bind(Session& s, Discovery& detection, int source, Config config, bool waiting = false) {
  s.usb->collect_hints(false);
  s.usb->request_snapshot();
  auto& selected = detection.inputs[source];
  // A saved button route can temporarily gain full instrument reports.
  // Keep the original permission to accept buttons on that same port.
  s.allow_buttons = config.method == Method::buttons;
  const bool switching = config.native() != (source != usb_index);
  if (switching) {
    // Axis ranges can differ between APIs. Keep the saved file untouched
    // and use the defaults until the player registers this input method.
    config = {};
    config.vid = selected.vid;
    config.pid = selected.pid;
  }
  if (!waiting) config.method = selected.method;
  s.config = config;
  s.selected = source;
  s.reconnect = waiting;
  s.await_release = source != usb_index;
  int pad_index = source;
  if (source == usb_index) {
    pad_index = -1;
    // Only suppress a pad if it independently followed the whole same test.
    // A connected DualSense on another user always remains available.
    if (selected.check.playable() && !is_xbox_guitar(selected.vid, selected.pid)) {
      for (int i = 0; i < kUsers; ++i) {
        if (detection.inputs[i].check.playable()) {
          if (pad_index != -1) { pad_index = -1; break; }
          pad_index = i;
        }
      }
    }
  } else {
    if (!waiting && s.usb->vendor() && !is_xplorer(s.usb->vendor(), s.usb->product()) &&
        (switching || s.usb->access_denied() || detection.inputs[usb_index].check.playable() ||
         (config.method == Method::buttons && is_x360_receiver(s.usb->vendor(), s.usb->product()))))
      s.receiver = s.usb->detected_location();
    s.usb.reset();
  }
  for (int i = 0; i < usb_index; ++i) {
    if (i != pad_index) s.pads->pad[i].close();
    else {
      const auto& pad = s.pads->pad[i];
      s.pad_user = pad.user;
      if (pad.port == kStandardPort) reserved_user.store(pad.user);
    }
  }
  if (pad_index < 0) s.pads.reset();
  s.report.line("selected source=%d method=%s duplicate_pad=%d assigned_user=%s", source,
                method_name(config.method), int(source == usb_index && pad_index >= 0),
                source == usb_index ? "USB" : s.report.role(s.pad_user));
}

PanelState panel(const char* title, const char* action, const char* description, const char* status,
                 const char* commands, const Check* check = nullptr) {
  PanelState view{title, action, description, status, commands, 0, 0, 0, 0, 0};
  if (check) {
    const auto& state = check->state;
    const auto mapped = to_xinput(state);
    view.stage = unsigned(check->step);
    view.frets = state.frets | state.solo_frets;
    view.strum = state.down ? 1 : state.up ? -1 : 0;
    view.whammy = (int(mapped.thumb_rx) + 32768) / 257;
    view.tilt = std::max(0, int(mapped.thumb_ry) / 128);
  }
  return view;
}
}  // namespace

extern "C" bool gh_guitar_user(int user) {
  return user >= 0 && reserved_user.load() == user;
}

UsbGuitar* registered_usb() noexcept { return current().usb.get(); }
bool registered_pad() noexcept { return current().selected >= 0 && current().selected < usb_index; }
uint16_t paired_receiver() noexcept { return current().receiver; }

bool read_pad(GuitarState& sample) noexcept {
  sample = {};
  auto& s = current();
  if (!registered_pad()) return false;
  auto& pad = s.pads->pad[s.selected];
  const uint64_t now = now_ms();
  if (s.retry && now >= s.retry) {
    s.retry = 0;
    pad.close();
    pad.open(s.pad_user, pad.port);
  } else if (s.retry && (pad.handle < 0 || pad.read_rc < 0)) {
    return false;
  }
  const auto gen = pad.generation;
  const bool was_connected = pad.connected;
  if (!pad.read(now) || (was_connected && pad.generation != gen)) {
    // Some adapters leave an old handle returning success with connected=0.
    // Keep polling for a quick return and refresh that handle once a second.
    if (!s.retry && !pad.connected) s.retry = now + 1000;
    if (!s.reconnect) s.report.line("gameplay pad disconnected rc=%d", pad.read_rc);
    s.connected = false;
    s.reconnect = true;
    return false;
  }
  s.retry = 0;
  if (pad.intercepted) {
    s.await_release = true;
    return true;
  }
  if (s.reconnect && !s.allow_buttons && !pad.instrument) return false;
  if (s.reconnect) {
    s.config.method = pad.instrument ? Method::instrument : Method::buttons;
    s.report.line("gameplay pad reconnected method=%s", method_name(s.config.method));
    s.await_release = true;
  }
  s.reconnect = false;
  // A held control at handoff or reconnection must not play a note or
  // navigate a menu. A neutral report arms the next press automatically.
  if (s.await_release) {
    s.await_release = pad.sample.frets || pad.sample.solo_frets ||
                      pad.sample.down || pad.sample.up || pad.sample.left || pad.sample.right ||
                      pad.sample.start || pad.sample.back || pad.sample.p1;
    if (s.await_release) return true;
  }
  if (!s.connected) {
    s.report.line("gameplay pad receiving instrument=%d", int(pad.instrument));
    s.connected = true;
  }
  sample = pad.sample;
  s.config.calibrate(sample);
  return true;
}

void usb_state(UsbGuitar& reader, GuitarState* sample) noexcept {
  auto& s = current();
  if (s.usb.get() != &reader || s.selected != usb_index) return;
  const bool matches = reader.vendor() == s.config.vid && reader.product() == s.config.pid;
  if (sample && matches) s.config.calibrate(*sample);
  const bool active = matches && reader.connected();
  if (s.connected != active) {
    if (active) {
      s.config.method = method_for(reader.route());
      if (is_x360_receiver(reader.vendor(), reader.product()))
        s.report.line("gameplay %s %s", reader.status(), reader.details());
    }
    s.report.line("gameplay USB %s method=%s", active ? "receiving" : "disconnected",
                  method_name(s.config.method));
    s.connected = active;
    if (!active && s.pads) {
      for (auto& pad : s.pads->pad) pad.close();
      reserved_user.store(-1);
    }
  }
}

void release() noexcept { current().clear(); }


void setup(InstallScreen& screen, const Profile& profile) {
  auto& s = current();
  s.clear();
  const auto shared = profile.root.parent_path().parent_path();
  s.report.launch_user = profile.user;
  s.report.begin(true);
  const Config cfg = shared_config(shared, s.report);
  s.report.line("scope=shared previous=%s assigned_user=%s port=%d", method_name(cfg.method),
                s.report.role(cfg.button_user), cfg.special_port ? kInstrumentPort : kStandardPort);
  const bool saved = cfg.method != Method::none;
  const auto offered = shared / ".guitar-offered";
  bool first = !saved;
  if (FILE* marker = std::fopen(offered.c_str(), "rb")) {
    first = false;
    std::fclose(marker);
  }
  s.pads = std::make_unique<Pads>();
  s.usb = std::make_unique<UsbGuitar>();
  if (saved && !cfg.native()) s.usb->prefer(cfg.vid, cfg.pid, cfg.usb_route());
  auto& pads = *s.pads;
  Discovery detection;
  bool registering = false;
  unsigned last_progress = 0;
  const bool button_mode = cfg.method == Method::buttons;
  uint64_t deadline = now_ms() + (first ? 10000 : button_mode ? 4000 : 2700);
  uint64_t hold = 0;
  uint64_t next_frame = 0;
  const auto mark_offered = [&] {
    if (first) {
      if (FILE* marker = std::fopen(offered.c_str(), "wb")) std::fclose(marker);
      first = false;
    }
  };

  while (screen.output().pixels()) {
    const uint64_t now = now_ms();
    pads.update(now, profile.user, registering || saved);
    uint32_t edges = 0, buttons = 0;
    for (const auto& p : pads.pad) {
      if (p.connected && !p.intercepted) {
        edges |= p.edges;
        buttons |= p.buttons;
      }
    }
    if (buttons & options) {
      if (!hold) hold = now;
    } else hold = 0;
    if (registering || saved) detection.read(pads, *s.usb, s.report, now);

    if (!registering) {
      const int restored = saved ? detection.resume(cfg, *s.usb, pads) : -1;
      const bool waiting = button_mode && restored >= 0 && restored < usb_index &&
                           (!pads.pad[restored].connected || pads.pad[restored].intercepted);
      if (button_mode && (edges & circle)) {
        s.report.line("DualSense selected for this session, saved settings retained");
        s.clear();
        return;
      } else if (buttons & triangle) {
        mark_offered();
        registering = true;
        detection = {};
        s.usb->request_snapshot();
        s.usb->collect_hints(true);
        s.report.begin(false);
        s.report.line("scope=shared service_rc=%d pad_init_rc=%d users_rc=%d previous=%s",
                      pads.service_rc, pads.init_rc, pads.users_rc, method_name(cfg.method));
        deadline = now + 120000;
        next_frame = 0;
      } else if (now >= deadline || ((edges & cross) && (!button_mode || restored >= 0))) {
        mark_offered();
        if (restored >= 0) {
          detection.summarize(s.report);
          const auto actual = detection.inputs[restored].method;
          if (waiting) s.report.line("waiting for saved PS5 buttons port=%d", pads.pad[restored].port);
          else if (button_mode && restored < usb_index)
            s.report.line("PS5 buttons auto restore=saved player port=%d user=%s",
                          pads.pad[restored].port, s.report.role(cfg.button_user));
          else if (actual == cfg.method) s.report.line("saved reader confirmed");
          else s.report.line("reader fallback preferred=%s selected=%s saved settings retained",
                             method_name(cfg.method), method_name(actual));
          bind(s, detection, restored, cfg, waiting);
        } else {
          if (button_mode)
            s.report.line("PS5 buttons unmatched binding=%s pads=%u",
                          cfg.button_user ? "saved player" : "legacy", detection.users);
          s.report.line("saved reader unavailable, normal gamepad and USB search remain active");
          s.clear();
        }
        return;
      } else if (now >= next_frame) {
        char message[128];
        const unsigned seconds = unsigned((deadline - now + 999) / 1000);
        const char* status = saved ? "Checking saved guitar" : "DualSense ready";
        if (waiting) status = "Waiting for guitar";
        else if (restored >= 0) status = button_mode && restored < usb_index ? "PS5 buttons ready" : "Guitar ready";
        std::snprintf(message, sizeof(message), "%s  /  Play in %u second%s",
                      status, seconds, seconds == 1 ? "" : "s");
        const char* detail = "Connect your cable or receiver. Turn on the guitar and choose a PS5 user if asked.";
        const char* commands = "Triangle   Register guitar      Cross   Continue to game\n"
                               "You can register again here on any launch.";
        if (button_mode) {
          commands = restored >= 0 ? "Triangle   Register again     Circle   DualSense     Cross   Play" :
                                     "Triangle   Register again     Circle   DualSense";
          if (waiting)
            detail = "Turn on the guitar for the saved player.\nThe game will keep checking as you play.";
          else if (restored >= 0)
            detail = "Guitar controls will start automatically.\nPress Circle to use DualSense instead.";
          else if (!cfg.button_user)
            detail = "This older setup has no assigned user.\nRegister once to save the guitar player.";
          else
            detail = "Turn on your guitar and choose the same\nPS5 user you used for registration.";
        }
        screen.instrument(panel("Player controls", button_mode ? "Saved guitar" : "Connect a guitar",
            detail, message, commands, button_mode && restored >= 0 && !waiting ?
            &detection.inputs[restored].check : nullptr));
        next_frame = now + 150;
      }
    } else {
      const int best = detection.leader;
      Candidate* c = best >= 0 ? &detection.inputs[best] : nullptr;
      Check* check = c ? &c->check : nullptr;
      if (check && unsigned(check->step) > last_progress) {
        last_progress = unsigned(check->step);
        deadline = now + 120000;
        next_frame = 0;
      }
      if (hold && now - hold >= 2000) {
        detection.summarize(s.report);
        s.report.line("cancelled, previous settings retained");
        s.clear();
        return;
      }
      if (now >= deadline) {
        detection.summarize(s.report);
        s.report.line("timeout, previous settings retained");
        screen.instrument(panel("Guitar setup", "Setup timed out", "Continuing with normal controls.",
            s.report.file ? "See /data/ghwor/logs/guitar-registration.log" : "Could not write the guitar log",
            "Hold Triangle after Disc Setup to try again."));
        sceKernelUsleep(2300000);
        s.clear();
        return;
      }
      const bool review = check && check->step == Step::review;
      if (check && check->playable() && !review && check->released) {
        if (c->method == Method::buttons) {
          check->step = Step::review;
          s.report.line("buttons only, analog controls unavailable");
        } else if (edges & options) {
          s.report.line("skipped=%s", instruction(check->step));
          check->skip_motion();
        }
      }
      if (review && (edges & cross) && !hold) {
        detection.summarize(s.report);
        auto result = check->settings(c->method, c->vid, c->pid);
        if (result.method == Method::buttons) {
          result.button_user = c->user;
          result.special_port = pads.pad[best].port == kInstrumentPort;
        }
        const bool stored = save(shared, result);
        s.report.line("config saved=%d", int(stored));
        bind(s, detection, best, result);
        screen.instrument(panel("Guitar setup", stored ? "Guitar saved" : "Ready for this session",
            stored ? "Guitar saved for all users on this PS5." :
                     "Could not save the settings. You can still play.",
            s.report.file ? "Log in /data/ghwor/logs/\nguitar-registration.log" : "Guitar log unavailable",
            "Release all buttons. Starting the game.", check));
        sceKernelUsleep(1600000);
        return;
      }
      if (review && (edges & triangle)) {
        s.report.line("retry");
        detection.summarize(s.report, false);
        detection = {};
        s.usb->request_snapshot();
        last_progress = 0;
        deadline = now + 120000;
        continue;
      }
      if (now >= next_frame) {
        char title[96], result[144], detail[150];
        const bool waiting = !check || check->step == Step::green;
        std::snprintf(title, sizeof(title), "%s  /  %s",
          best == usb_index ? guitar_name(c->vid, c->pid) : "Guitar registration",
          waiting ? "Connect" : method_name(c->method));
        const char* action = check ? instruction(check->step) : "Connect your guitar";
        const char* commands = "Hold Options for 2 seconds to cancel";
        if (waiting) {
          if (is_x360_receiver(s.usb->vendor(), s.usb->product()))
            std::snprintf(detail, sizeof(detail), "%s", s.usb->connected() ?
                "Xbox 360 guitar linked. Press green." :
                "Use the Xbox 360 receiver directly.\nTurn the guitar off and on, then press green.\nPair with the receiver if needed.");
          else std::snprintf(detail, sizeof(detail), "Connect one guitar and press green.\nMulti-platform Les Paul uses P3, dial 1.\nChoose a PS5 user if asked.");
          std::snprintf(result, sizeof(result), "%u PS5 pad%s  /  %.75s",
                        detection.users, detection.users == 1 ? "" : "s", s.usb->status());
          commands = "Hold Options for 2 seconds to cancel and keep the report\n/data/ghwor/logs/guitar-registration.log";
        } else if (review) {
          std::snprintf(detail, sizeof(detail), "Frets and strum verified\nWhammy %s   Tilt %s\nStar button %s   Pause %s",
            check->bar ? "OK" : "untested", check->tilt ? "OK" : "untested",
            check->power ? "OK" : "untested", check->start ? "OK" : "untested");
          std::snprintf(result, sizeof(result), "%s", is_p3_guitar(c->vid, c->pid) ?
            "Tap Start, then Select separately.\nCheck Pause and Star button above." :
            c->method == Method::buttons ?
            "Button mode has no analog bar or tilt.\nTry P1 or touchpad for Star Power." :
            "Try Options and your Star Power button.\nTest the solo frets if available.");
          commands = "Cross   Save and play     Triangle   Retry\nHold Options for 2 seconds to cancel";
        } else {
          std::snprintf(detail, sizeof(detail), "%s",
              !check->released && check->step != Step::chord ? "Release the frets and strum bar first." :
              check->step == Step::chord ? "Hold green and red together. Strum down, then release." :
              check->step == Step::bar ? "Move the bar fully, then let it rest." :
              check->step == Step::tilt ? "Tilt the guitar upwards, then return to playing position." :
              "Use the same guitar for each step.\nRelease before the next control.");
          std::snprintf(result, sizeof(result), "Check %u of 10    /    %s", unsigned(check->step)+1,
            check->playable() ? "Optional" : "Required");
          if (check->playable()) commands = "Tap Options to skip this motion check\nHold Options for 2 seconds to cancel";
        }
        screen.instrument(panel(title, action, detail, result, commands, check));
        next_frame = now + 16;
      }
    }
    sceKernelUsleep(registering || saved ? 2000 : 14000);
  }
  s.report.line("display closed");
  s.clear();
}
}  // namespace gh::guitar

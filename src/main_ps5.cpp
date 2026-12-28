// The app CRT calls this entry after running the PS5 preinit and C++ arrays.
#include "ghwor_app.h"
#include "gh/version.h"
#include "gh/diagnostic.h"
#include "gh/graphics.h"
#include "gh/installer.h"
#include "gh/install_screen.h"
#include "gh/profile.h"
#include "gh/registration.h"
#include <ps5platform/fp.h>
#include <ps5platform/klog.h>
#include <rex/chrono.h>
#include <time.h>
#include <chrono>
#include <thread>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <system_error>

extern "C" int sceKernelUsleep(unsigned);
extern "C" void ps5_thread_stacks(unsigned*, unsigned*);

namespace {
using namespace std::chrono_literals;
constexpr char home[] = "/data/ghwor";
constexpr char controls[] =
    "Press Cross to retry Disc Setup or Triangle for Fret Test. Close the game from the PS5 menu.";

// Log before static initialization. A failed constructor cannot open boot.log.
void preinit() {
  sceKernelDebugOutText(0, "[GHWoR] " GHWOR_PS5_VERSION " native app entry, starting constructors\n");
  ps5_fp_ieee();
}
__attribute__((section(".preinit_array"), used)) void (*const early)() = preinit;

// compiler-rt detects CPU features at priority 90.
__attribute__((constructor(101))) void cpu_ready() {
  sceKernelDebugOutText(0, "[GHWoR] " GHWOR_PS5_VERSION " CPU initialization complete\n");
}

class BootLog {
 public:
  BootLog() {
    std::error_code ec;
    std::filesystem::create_directory(home, ec);
    if (!ec) std::filesystem::create_directory("/data/ghwor/logs", ec);
    if (!ec) file_ = std::fopen("/data/ghwor/logs/boot.log", "wb");
    if (!file_) {
      const int code = ec ? ec.value() : errno;
      char message[220];
      std::snprintf(message, sizeof(message), "Cannot open /data/ghwor/logs/boot.log (%d) %s",
                    code, std::strerror(code));
      write(message);
    }
  }
  ~BootLog() {
    if (file_) std::fclose(file_);
  }
  void write(const char* line) {
    char record[512];
    std::snprintf(record, sizeof(record), "[GHWoR] %.488s\n", line);
    sceKernelDebugOutText(0, record);
    if (file_) {
      std::fprintf(file_, "%s\n", line);
      std::fflush(file_);
    }
  }
 private:
  std::FILE* file_ = nullptr;
};

bool setup(BootLog& log, gh::InstallScreen& screen) {
  using gh::install::Kind;
  gh::install::Event warning{}, error{};
  auto display = [&](const gh::install::Event& event, const char* hint) {
    screen.show(event.title.c_str(), event.detail.c_str(), event.percent, hint);
  };
  screen.show("Checking discs", "Reading /data/ghwor/isos/", -1,
              "Keep the console on and leave your ISO files in place.");
  log.write("Scanning /data/ghwor/isos");
  auto result = gh::install::prepare(home, [&](const gh::install::Event& e) {
    if (e.kind != Kind::progress || e.percent <= 0 || e.percent == 100 ||
        (e.detail.starts_with("1 of ") && e.detail.ends_with(" songs")))
      log.write((e.title + " - " + e.detail).c_str());
    if (e.kind == Kind::warning) warning = e;
    if (e.kind == Kind::error) error = e;
    if (e.kind == Kind::progress)
      display(e, "Keep the console on and leave your ISO files in place.");
  });
  if (result.warnings) {
    display(warning, "Check /data/ghwor/logs/boot.log for details. Keep the ISO until the import succeeds.");
    std::this_thread::sleep_for(5s);
  }
  if (!result.ready) {
    display(error, controls);
  } else {
    const bool added = result.installed || result.imported || result.looks;
    const char* hint = result.warnings
        ? "Keep any failed ISOs and check /data/ghwor/logs/boot.log."
        : added ? "Quickplay+ for songs. Finish profile setup, then use Change Rocker in the lobby."
                : "Add more discs to /data/ghwor/isos/ before launch.";
    std::string summary;
    if (result.songs) summary = std::to_string(result.songs) + " songs";
    if (result.looks) {
      if (!summary.empty()) summary += " and ";
      summary += std::to_string(result.looks) + (result.looks == 1 ? " character look" : " character looks");
    }
    display({Kind::progress, "Disc setup complete",
             summary.empty() ? "Warriors of Rock is installed." : summary + " imported.", 100}, hint);
    std::this_thread::sleep_for(added ? 3800ms : 400ms);
  }
  return result.ready;
}

gh::Profile open_profile(BootLog& log, gh::InstallScreen& screen) {
  const auto player = gh::launch_profile(home);
  log.write(("PS5 save folder " + player.root.string()).c_str());
  const auto state = gh::prepare_profile(player, [&] {
    const auto prompt = "Copy the shared RC3 save to " + player.name + "?";
    screen.show("Existing save found", prompt.c_str(), -1,
                "Hold Square on your DualSense for 1 second to copy it. Wait 8 seconds to start fresh.");
    if (!gh::import_rc3_requested(player.user)) return false;
    screen.show("Copying save", "Keeping the original in place.", -1, "Keep the console on.");
    return true;
  });
  const char* status = state == gh::ProfileState::imported ? "RC3 save copied" :
                       state == gh::ProfileState::created ? "New profile" : "Profile loaded";
  log.write(status);
  gh::render::mode = gh::read_graphics(player.root);
  const auto label = std::string(gh::render::selected().label) + "  /  Saving progress for " + player.name;
  screen.show(status, label.c_str(), -1,
              "Hold Options for graphics, or wait to play.\nDualSense frets from green to orange   L2  L1  R1  R2  Cross");
  if (auto choice = gh::choose_graphics(player.user, gh::render::mode, [&](auto mode) {
        screen.graphics(mode, gh::render::mode);
      })) {
    gh::render::mode = *choice;
    if (!gh::save_graphics(player.root, *choice)) {
      log.write("Could not save graphics preference. Applying for this launch.");
      screen.show("Graphics", "Using this mode for one launch.", -1, "Could not save the graphics setting.");
      std::this_thread::sleep_for(1800ms);
    }
  }
  const auto& graphics = gh::render::selected();
  char description[160];
  std::snprintf(description, sizeof(description), "PS5 graphics - %s / %s / %ux%u / notes 60 / stage %d",
                graphics.label, graphics.filter, graphics.width, graphics.height, graphics.full_scene ? 60 : 30);
  log.write(description);
  return player;
}

// The native shell owns process termination. Returning from main enters
// the CRT exit path, which produced SIGSYS on the console after RC5 errors.
[[noreturn]] void wait_for_close() {
  sceKernelDebugOutText(0, "[GHWoR] Waiting for Close Game from the PS5 menu\n");
  for (;;) sceKernelUsleep(1000000);
}

[[noreturn]] void final_screen(const char* title, const char* message) {
  gh::InstallScreen screen;
  if (screen.open())
    screen.show(title, message, -1, "Close the game from the PS5 menu. See [GHWoR] in klog for details.");
  wait_for_close();
}

void disc_setup(BootLog& log, gh::InstallScreen& screen) {
  bool test = gh::fret_test_requested();
  for (;;) {
    if (test) {
      log.write("Opening Fret Test");
      const int rc = gh::run_fret_test(screen.output(), [&log](const char* line) { log.write(line); });
      if (!screen.open()) wait_for_close();
      screen.show(rc ? "Fret Test stopped" : "Fret Test finished",
                  "Press Cross to scan your ISOs.", -1, controls);
    } else if (setup(log, screen)) {
      return;
    }
    log.write("Waiting for Cross to retry or Triangle for Fret Test");
    test = gh::wait_for_setup_action() == gh::SetupAction::fret_test;
  }
}
}  // namespace

int main(int argc, char** argv) {
  sceKernelDebugOutText(0, "[GHWoR] " GHWOR_PS5_VERSION " native main reached\n");
  try {
    BootLog log;
    log.write("GHWoR PS5 " GHWOR_PS5_VERSION " (Ultimate Edition 2.2.0). Opening the display.");
    gh::InstallScreen screen;
    if (!screen.open()) {
      log.write("Setup display unavailable, refusing to start an invisible installation");
      wait_for_close();
    }
    screen.show("Warriors of Rock", "Checking your installation shortly.", -1,
                "Hold Triangle now for Fret Test. Hold Options when your profile loads to change graphics.");
    log.write("First setup frame submitted");
    disc_setup(log, screen);
    gh::Profile player;
    try {
      player = open_profile(log, screen);
    } catch (const std::exception& e) {
      log.write(e.what());
      screen.show("Save profile unavailable", e.what(), -1,
                  "Close the game and relaunch with your PS5 user. No shared save will be used.");
      wait_for_close();
    }
    gh::guitar::setup(screen, player);
    log.write("Guitar setup finished. Registration reports are in /data/ghwor/logs/");
    // Return VideoOut before the Vulkan swapchain opens the display.
    screen.close();
    log.write("Initializing the PS5 runtime");
    std::string failure;
    {
      GhworApp game(player);
      if (auto init = game.Init(rex::CLIArgList::Parse(argc, argv)); !init) {
        failure = init.error().GetDescription();
      } else if (rex::app::IsShutdownRequested()) {
        failure = "Check the disc version. Expected default.xex CRC32 62201F03.";
      } else if (auto launch = game.LaunchTitle(); !launch) {
        failure = launch.error().GetDescription();
      } else {
        log.write("Title launched");
        unsigned live = 0, cached = 0;
        ps5_thread_stacks(&live, &cached);
        char stacks[100];
        std::snprintf(stacks, sizeof(stacks), "Direct memory thread stacks at launch: %u live, %u cached",
                      live, cached);
        log.write(stacks);
        timespec resolution{};
        const auto ns = clock_getres(CLOCK_MONOTONIC, &resolution) == 0
                            ? static_cast<long long>(resolution.tv_nsec) : -1LL;
        const auto [numerator, denominator] = rex::Clock::GetGuestTickRatio();
        char clock[170];
        std::snprintf(clock, sizeof(clock),
                      "PS5 clock resolution %lld ns, host %llu Hz, guest %llu Hz, tick ratio %llu/%llu",
                      ns, static_cast<unsigned long long>(rex::Clock::GetHostTickFrequency()),
                      static_cast<unsigned long long>(rex::Clock::GetGuestTickFrequency()),
                      static_cast<unsigned long long>(numerator),
                      static_cast<unsigned long long>(denominator));
        log.write(clock);
        game.Run();
      }
      if (!failure.empty()) log.write(failure.c_str());
      log.write("Shutting down");
      const int result = game.Shutdown();
      if (result && failure.empty()) failure = "Shutdown returned " + std::to_string(result);
    }
    log.write("Shutdown complete");
    if (!failure.empty()) final_screen("Game stopped", failure.c_str());
    final_screen("Session finished", "The game has shut down.");
  } catch (const std::exception& error) {
    sceKernelDebugOutText(0, "[GHWoR] Exception at startup\n");
    sceKernelDebugOutText(0, error.what());
    final_screen("Startup stopped", error.what());
  } catch (...) {
    sceKernelDebugOutText(0, "[GHWoR] Unknown exception\n");
    final_screen("Startup stopped", "Unknown exception");
  }
}

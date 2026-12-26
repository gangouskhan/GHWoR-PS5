// Run the real systems through initialization and shutdown, without an XEX.
#include "gh/ps5_title.h"
#include <rex/app/title_app.h>
#include <rex/ppc/image.h>
#include <cstdio>

namespace {
constexpr rex::ppc::PPCImage no_image{};
class Probe final : public rex::app::TitleApp {
 public:
  Probe() : TitleApp("ghwor_probe", no_image) {}
  void OnModules(std::vector<std::string>& names) override { names.clear(); }
  void OnRegisterModules(std::vector<rex::IModule*>& modules) override {
    gh::register_systems(modules);
    TitleApp::OnRegisterModules(modules);
  }
  rex::Result<void> OnConfigure(rex::SettingsRegistry& settings) override {
    REX_TRY_VOID(TitleApp::OnConfigure(settings));
    const auto profile = gh::launch_profile("/data/ghwor");
    return gh::configure_ps5(settings, profile);
  }
};
}

int main(int argc, char** argv) {
  Probe app;
  auto started = app.Init(rex::CLIArgList::Parse(argc, argv));
  if (started) std::puts("GHWoR PS5 runtime initialized without a guest");
  else std::fprintf(stderr, "Initialization failed: %s\n", started.error().message.c_str());
  const int result = app.Shutdown();
  return started ? result : 1;
}

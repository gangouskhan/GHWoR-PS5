// Integration test against the pinned host SDK. Run via scripts/test-rex-profile.sh.
// No guest executable is loaded. Each invocation simulates a separate launch.
#include "gh/rex_profile.h"
#include "gh/installer.h"
#include "codegen/tool_runtime.h"
#include <rex/filesystem/file_system.h>
#include <rex/kernel/title_runtime.h>
#include <rex/kernel/types/content.h>
#include <rex/xam/content_manager.h>

#include <array>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string_view>

namespace fs = std::filesystem;
static int account;
extern "C" {
int sceUserServiceInitialize(const void*) { return 0; }
int sceUserServiceTerminate() { return 0; }
int sceUserServiceGetInitialUser(int* value) { *value = account; return 0; }
int sceUserServiceGetUserName(int, char* name, size_t size) {
  std::snprintf(name, size, "Player");
  return 0;
}
}

class TestHost final : public rex::codegen::ToolApp {
 public:
  TestHost(const fs::path& home, const gh::Profile& player)
      : ToolApp("profile_test", home), profile(player) {}
  rex::Result<void> OnConfigure(rex::SettingsRegistry& registry) override {
    REX_TRY_VOID(ToolApp::OnConfigure(registry));
    return gh::bind_profile(registry, profile);
  }
  const gh::Profile& profile;
};

int main(int argc, char** argv) {
  assert(argc == 4);
  const auto home = fs::absolute(argv[1]);
  account = std::atoi(argv[2]);
  const bool create = std::string_view(argv[3]) == "create";
  const auto profile = gh::launch_profile(home);
  const auto state = gh::prepare_profile(profile, [] { assert(false); return false; });
  assert(state == (create ? gh::ProfileState::created : gh::ProfileState::existing));
  TestHost app(home, profile);
  auto tool = app.Open(home / "assets");
  if (!tool) {
    std::fprintf(stderr, "%s\n", tool.error().GetDescription().c_str());
    return 1;
  }
  auto& title = tool->GetRuntime();
  auto& manager = title.GetContentManager();
  constexpr uint64_t offline = 0xB13EBABEBABEBABEull;
  rex::kernel::XCONTENT_AGGREGATE_DATA data{};
  data.device_id = 1;
  data.content_type = rex::kernel::XContentType::kSavedGame;
  data.SetFileName("career");
  data.xuid = offline;
  data.title_id = gh::install::kWarriors;
  const auto packs = manager.ListContent(1, 0, rex::kernel::XContentType::kMarketplaceContent,
                                         gh::install::kWarriors);
  assert(packs.size() == 1 && packs[0].GetFileName() == "shared-pack");
  assert(manager.HasContent(offline, data) == !create);
  if (create) {
    assert(manager.CreateContent("save", offline, data));
    assert(manager.WriteContentHeaderFile(offline, data));
  } else {
    assert(manager.OpenContent("save", offline, data));
  }
  {
    using namespace rex::filesystem;
    OpenOptions opts;
    if (create) {
      opts.disposition = Disposition::kCreate;
      opts.access = Access::kWriteAccess;
    }
    auto opened = title.GetFileSystem().Open("save:\\progress", opts);
    assert(opened);
    std::array<uint8_t, 4> bytes{0x13, 0x45, 0x89, uint8_t(account)};
    if (create) {
      assert(opened->file->Write(bytes, 0) == bytes.size());
    } else {
      std::array<uint8_t, 4> actual{};
      assert(opened->file->Read(actual, 0) == actual.size() && actual == bytes);
    }
  }
  assert(manager.CloseContent("save"));
  const auto base = profile.root / "B13EBABEBABEBABE/41560883";
  assert(fs::file_size(base / "00000001/career/progress") == 4);
  assert(fs::is_regular_file(base / "Headers/00000001/career.header"));
  assert(!fs::exists(home / "userdata/B13EBABEBABEBABE"));
  std::printf("Player %d %s a separate save and saw the shared pack.\n", account,
              create ? "created" : "reopened");
}

// Run via scripts/test-legacy-scores.sh. Each invocation is a fresh game session.
// Use ReX guest memory, the generated tag functions and the port's real score hooks.
#include "ghwor_pch.h"
#include "gh/rex_profile.h"
#include "clonehero_scores.h"
#include "guest_qb.h"
#include "codegen/tool_runtime.h"
#include <rex/kernel/heap.h>
#include <rex/kernel/title_runtime.h>
#include <cassert>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
using namespace guest_qb;
static int account;
extern "C" {
int sceUserServiceInitialize(const void*) { return 0; }
int sceUserServiceTerminate() { return 0; }
int sceUserServiceGetInitialUser(int* user) { *user = account; return 0; }
int sceUserServiceGetUserName(int, char* name, size_t size) {
  std::snprintf(name, size, "Player");
  return 0;
}
}

class ScoreHost final : public rex::codegen::ToolApp {
 public:
  ScoreHost(const fs::path& home, const gh::Profile& player)
      : ToolApp("legacy_scores", home), profile(player) {}
  rex::Result<void> OnConfigure(rex::SettingsRegistry& registry) override {
    REX_TRY_VOID(ToolApp::OnConfigure(registry));
    return gh::bind_profile(registry, profile);
  }
  const gh::Profile& profile;
};

void GHWoRCloneHeroSetupTagsEnter(PPCRegister&);
void GHWoRCloneHeroSetupTagsLeave(PPCRegister&);
void GHWoRCloneHeroTagFindHook(PPCRegister&, PPCRegister&);
bool GHWoRCloneHeroTagHook(PPCRegister&, PPCRegister&, PPCRegister&, PPCRegister&);

// All tables have capacity. Allow normal writes and retain the params address
// in place of the game's schema-specific packed value to inspect each call.
void GHWoRHashPoolHook(PPCRegister&) {}
REX_EXTERN(sub_822A9780) { ctx.r3.u32 = 1; }
REX_EXTERN(sub_822B0EC0) { S32(base, ctx.r3.u32, ctx.r5.u32); }
REX_EXTERN(sub_822B1000) { S32(base, ctx.r3.u32, ctx.r4.u32); }
#include "song_tags.inc"

static std::string contents(const fs::path& path) {
  std::ifstream file(path);
  return {std::istreambuf_iterator<char>(file), {}};
}

int main(int argc, char** argv) {
  assert(argc >= 4);
  const auto home = fs::absolute(argv[1]);
  account = std::atoi(argv[2]);
  const std::string_view mode = argv[3];
  const auto profile = gh::launch_profile(home);
  const auto state = gh::prepare_profile(profile, [] { return false; });
  assert(state == (mode == "create" ? gh::ProfileState::created : gh::ProfileState::existing));
  const auto scores = profile.root / "clonehero/scores.txt";
  const auto before = contents(scores);
  assert(before.empty() == (mode == "create"));
  ScoreHost app(home, profile);
  auto tool = app.Open(home / "assets");
  assert(tool);
  auto& heap = tool->GetRuntime().GetGuestHeap();
  auto* base = GuestBase();
  assert(base && base == tool->GetRuntime().GetMembase().GetBase());

  // Same synthetic stem across three games must yield distinct records.
  std::vector<std::string> ids;
  if (argc == 4) ids = {"gh2_12345678", "gh3_12345678", "gha_12345678"};
  for (int i = 4; i < argc; ++i) {
    std::ifstream manifest(argv[i]);
    const auto old = ids.size();
    for (std::string line; std::getline(manifest, line);)
      if (line.starts_with("id=")) ids.push_back(Trim(line.substr(3)));
    assert(ids.size() > old);
  }
  assert(ids.size() >= 2);
  if (mode == "remove") ids.pop_back();
  std::map<uint32_t, std::string> songs;
  for (const auto& id : ids) assert(songs.emplace(QbKey(id), id).second);
  assert(clonehero_scores::Init(base, &heap, songs));

  // The game's normal table gets three nodes for a base song, an older
  // import and the Quickplay+ aggregate. New songs use their own table.
  constexpr uint32_t native[] = {0xA483D602, 0xDF5A0801, 0x27D4C7D6};
  const auto stack = heap.SystemHeapAlloc(4096);
  const auto table = heap.SystemHeapAlloc(128);
  const auto scratch = heap.SystemHeapAlloc(1 << 20);
  assert(stack && table && scratch);
  Arena arena(base, scratch, 1 << 20);
  std::memset(base + table, 0, 128);
  S32(base, table, table + 32);
  S32(base, table + 4, 8);
  S32(base, table + 8, table + 64);
  S32(base, table + 64, table + 80);
  S32(base, table + 80, table + 96);
  auto find = [&](uint32_t key) {
    PPCContext ctx{};
    ctx.r1.u32 = stack + 4096;
    ctx.r3.u32 = table;
    ctx.r4.u32 = key;
    sub_822A96D0(ctx, base);
    return ctx.r3.u32;
  };
  auto write = [&](uint32_t key, uint32_t params) {
    PPCContext ctx{};
    ctx.r1.u32 = stack + 4096;
    ctx.r3.u32 = table;
    ctx.r4.u32 = key;
    ctx.r5.u32 = params;
    sub_822A9938(ctx, base);
    const auto tag = find(key);
    assert(tag);
    return L32(base, tag);
  };
  const auto stars = QbKey("song_stars"), score = QbKey("score");
  uint32_t saved[std::size(native)]{};
  for (size_t i = 0; i < std::size(native); ++i) {
    const auto key = native[i];
    assert(!songs.contains(key));
    StructBuilder original(base, arena);
    original.Add(key == 0x27D4C7D6 ? 0x04D9716D : stars, kTypeInteger, 5 + i);
    saved[i] = original.address();
    assert(write(key, saved[i]) == saved[i]);
  }
  assert(L32(base, table + 24) == 3);
  StructBuilder defaults(base, arena);
  defaults.Add(stars, kTypeInteger, 0);
  defaults.Add(score, kTypeInteger, 0);
  PPCRegister reg{};
  GHWoRCloneHeroSetupTagsEnter(reg);
  for (size_t i = 0; i < ids.size(); ++i) {
    const auto key = QbKey(ids[i]);
    assert(!find(key));
    const auto params = write(key, defaults.address());
    const bool improved = mode == "remove" || mode == "restore";
    const auto expected_stars = account + 1u + (i % 2) + improved;
    const auto expected_score = (i + 1) * 10000 + account * 100 + improved;
    auto value = [&](uint32_t field) {
      const auto c = Component(base, params, field);
      assert(c && base[c + 2] == kTypeInteger);
      return L32(base, c + 8);
    };
    assert(value(stars) == (mode == "create" ? 0 : expected_stars));
    assert(value(score) == (mode == "create" ? 0 : expected_score));
  }
  GHWoRCloneHeroSetupTagsLeave(reg);
  assert(contents(scores) == before);

  // The results script decides whether a best improved. Simulate its writes
  // in separate updates so an omitted field must survive a subsequent write.
  auto update = [&](uint32_t key, uint32_t field, uint32_t value) {
    StructBuilder params(base, arena);
    params.Add(field, kTypeInteger, value);
    assert(write(key, params.address()) == params.address());
  };
  if (mode == "create" || mode == "improve") {
    for (size_t i = 0; i < ids.size(); ++i) {
      const auto key = QbKey(ids[i]);
      update(key, stars, account + 1 + (i % 2) + (mode == "improve"));
      update(key, score, (i + 1) * 10000 + account * 100 + (mode == "improve"));
    }
    assert(contents(scores) != before);
  } else if (mode == "remove") {
    update(QbKey(ids.front()), QbKey("plays"), 3);
    assert(contents(scores) != before);
  }
  for (size_t i = 0; i < std::size(native); ++i) {
    assert(L32(base, find(native[i])) == saved[i]);
    const auto field = native[i] == 0x27D4C7D6 ? 0x04D9716D : stars;
    assert(L32(base, Component(base, saved[i], field) + 8) == 5 + i);
  }
  assert(L32(base, table + 24) == 3 && !arena.failed());
  assert(!fs::exists(home / "userdata/clonehero/scores.txt"));
  std::printf("Player %d passed %s with %zu song tags.\n", account, argv[3], ids.size());
}

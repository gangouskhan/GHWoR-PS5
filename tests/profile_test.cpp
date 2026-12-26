#include "gh/profile.h"
#include "gh/graphics.h"
#include "gh/installer.h"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace {
int user = 0x12345678, lookup = 0, owned = 0;
bool service_running = false;
const char* name = "Sam";

struct Temp {
  char path[64] = "/tmp/ghwor-profile-XXXXXX";
  Temp() { assert(mkdtemp(path)); }
  ~Temp() { fs::remove_all(path); }
};

void write(const fs::path& path, const std::string& value) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out << value;
  out.close();
  assert(out);
}
std::string read(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  assert(in);
  return std::string(std::istreambuf_iterator<char>(in), {});
}
void fails(auto action) {
  try { action(); } catch (const std::exception&) { return; }
  assert(false);
}
}  // namespace

extern "C" {
int sceUserServiceInitialize(const void*) {
  if (service_running) return -1;
  ++owned;
  return 0;
}
int sceUserServiceTerminate() { assert(owned == 1); --owned; return 0; }
int sceUserServiceGetInitialUser(int* out) { *out = user; return lookup; }
int sceUserServiceGetUserName(int id, char* text, size_t size) {
  assert(id == user);
  if (!name) return -2;
  std::snprintf(text, size, "%s", name);
  return 0;
}
}

int main() {
  using State = gh::ProfileState;
  Temp temp;
  const fs::path home = fs::path(temp.path) / "data/ghwor";
  const auto data = home / "userdata";
  const auto profiles = data / "profiles";
  const auto save = fs::path("B13EBABEBABEBABE/41560883/00000001/SAVE/slot");
  const auto header = fs::path("B13EBABEBABEBABE/41560883/Headers/00000001/SAVE.header");
  const auto achievement = fs::path("achievements/41560883.toml");
  const auto settings = fs::path("41560883/profile/63E83FFF");
  const auto scores = fs::path("clonehero/scores.txt");
  auto never = [] { assert(false); return false; };
  auto yes = [] { return true; };
  for (const int id : {-1, 0, 0xff}) {
    user = id;
    fails([&] { gh::launch_profile(home); });
  }
  user = 0x12345678;
  lookup = -5;
  fails([&] { gh::launch_profile(home); });
  assert(owned == 0 && !fs::exists(home));
  lookup = 0;
  const auto library = gh::install::content(home) / "pack/songs.txt";
  write(library, "shared");
  const auto a = gh::launch_profile(home);
  assert(a.root == profiles / "12345678" && a.name == "Sam");
  assert(gh::prepare_profile(a, never) == State::created);
  for (const auto& p : {a.root / save, a.root / header, a.root / achievement,
                        a.root / scores, a.root / settings, a.config(), a.options()}) write(p, "first");

  // Two accounts with the same display name still have different saves.
  service_running = true;
  user = 0x1abcdf01;
  const auto b = gh::launch_profile(home);
  assert(!owned && b.name == a.name && b.root == profiles / "1ABCDF01");
  assert(gh::prepare_profile(b, never) == State::created && fs::is_empty(b.root));
  using M = gh::render::Mode;
  assert(gh::read_graphics(a.root) == M::rhythm);
  assert(gh::save_graphics(a.root, M::stage));
  assert(gh::read_graphics(b.root) == M::rhythm);
  assert(gh::save_graphics(b.root, M::original));
  assert(gh::read_graphics(a.root) == M::stage);
  assert(gh::save_graphics(a.root, M::performance));
  assert(!gh::save_graphics(a.root, M(99)));
  assert(gh::read_graphics(a.root) == M::performance);
  assert(!fs::exists(a.root / "graphics.txt.tmp"));
  assert(gh::read_graphics(b.root) == M::original);
  write(b.root / "graphics.txt", "junk");
  assert(gh::read_graphics(b.root) == M::rhythm);
  write(b.root / save, "second");
  write(b.options(), "second");
  name = "../renamed";
  user = a.user;
  const auto again = gh::launch_profile(home);
  assert(again.root == a.root && gh::prepare_profile(again, never) == State::existing);
  assert(read(again.root / save) == "first" && read(again.options()) == "first");
  assert(read(b.root / save) == "second" && read(b.options()) == "second");
  name = nullptr;
  assert(gh::launch_profile(home).root == a.root);
  assert(!fs::exists(data / save) && read(library) == "shared");

  // RC3 had a shared save, a nested User directory, and no PS5 owner.
  write(data / save, "original");
  write(data / header, "header");
  write(data / "41560883/profile/User/63E83FFF", "settings");
  write(data / achievement, "unlocks");
  write(data / scores, "scores");
  write(data / "ghwor.toml", "user-config");
  write(home / "ghwor_options.toml", "options");
  assert(gh::prepare_profile(a, never) == State::existing);
  user = 3;
  auto c = gh::launch_profile(home);
  bool offered = false;
  assert(gh::prepare_profile(c, [&] { offered = true; return false; }) == State::created);
  assert(offered && fs::is_empty(c.root) && read(data / save) == "original");
  user = 4;
  auto d = gh::launch_profile(home);
  fs::create_directory_symlink(a.root, d.root);
  fails([&] { gh::prepare_profile(d, yes); });
  fs::remove(d.root);
  const auto link = (data / save).parent_path() / "linked";
  fs::create_symlink(library, link);
  fails([&] { gh::prepare_profile(d, yes); });
  assert(!fs::exists(d.root) && read(library) == "shared");
  fs::remove(link);
  assert(gh::prepare_profile(d, yes) == State::imported);
  assert(read(d.root / save) == "original" && read(d.root / header) == "header");
  assert(read(d.root / achievement) == "unlocks" && read(d.root / settings) == "settings");
  assert(read(d.root / scores) == "scores" && read(d.config()) == "user-config");
  assert(read(d.options()) == "options" && !fs::exists(d.root / "0000000000000000"));
  write(d.root / save, "new");
  assert(gh::prepare_profile(d, never) == State::existing && read(d.root / save) == "new");
  user = 5;
  const auto e = gh::launch_profile(home);
  assert(gh::prepare_profile(e, never) == State::created && fs::is_empty(e.root));
  assert(read(data / save) == "original" && read(library) == "shared");
  assert(read(a.root / save) == "first" && read(b.root / save) == "second");
  std::puts("PS5 per-user saves, relaunch, rename, shared library and RC3 import passed.");
}

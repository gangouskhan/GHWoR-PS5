#include "gh/profile.h"

#include <algorithm>
#include <cstdio>
#include <fstream>
#include <stdexcept>
#include <system_error>

extern "C" {
int sceUserServiceInitialize(const void*);
int sceUserServiceGetInitialUser(int*);
int sceUserServiceGetUserName(int, char*, size_t);
int sceUserServiceTerminate();
}

namespace gh {
namespace fs = std::filesystem;
namespace {
struct UserService {
  // The pad driver or the launcher may already own an initialization.
  bool owned = sceUserServiceInitialize(nullptr) == 0;
  ~UserService() { if (owned) sceUserServiceTerminate(); }
};

void folder(const fs::path& path) {
  if (fs::is_symlink(path))
    throw std::runtime_error("Linked save folder: " + path.string());
  fs::create_directory(path);
}

constexpr char saves[] = "B13EBABEBABEBABE/41560883";
constexpr char settings[] = "41560883/profile/User";
constexpr char unlocks[] = "achievements/41560883.toml";
constexpr char scores[] = "clonehero/scores.txt";
constexpr char imported[] = ".rc3-imported";

bool unclaimed(const fs::path& profiles, const fs::path& data) {
  if (!fs::is_directory(data / saves) && !fs::is_directory(data / settings) &&
      !fs::is_regular_file(data / unlocks) && !fs::is_regular_file(data / scores)) return false;
  for (const auto& entry : fs::directory_iterator(profiles)) {
    if (!entry.is_symlink() && entry.is_directory() &&
        entry.path().filename().string().size() == 8 && fs::exists(entry.path() / imported))
      return false;
  }
  return true;
}

// Copy only the title's old profile files. In particular, do not walk the
// shared DLC tree, shader cache or ISOs. Reject links, including ancestors.
void copy_tree(const fs::path& from, const fs::path& to) {
  if (fs::is_symlink(from)) throw std::runtime_error("Linked RC3 save: " + from.string());
  if (fs::is_directory(from)) {
    fs::create_directories(to);
    for (const auto& entry : fs::directory_iterator(from))
      copy_tree(entry.path(), to / entry.path().filename());
  } else if (fs::is_regular_file(from)) {
    fs::create_directories(to.parent_path());
    fs::copy_file(from, to);
    if (fs::file_size(from) != fs::file_size(to))
      throw std::runtime_error("Incomplete RC3 save copy");
  } else {
    throw std::runtime_error("Unexpected RC3 save entry: " + from.string());
  }
}

void copy_legacy(const fs::path& data, const fs::path& stage) {
  auto copy = [&](const fs::path& base, const fs::path& source, const fs::path& dest) {
    auto path = base;
    for (const auto& part : source) {
      path /= part;
      if (fs::is_symlink(path)) throw std::runtime_error("Linked RC3 save: " + path.string());
      if (!fs::exists(path)) return;
    }
    copy_tree(path, stage / dest);
  };
  copy(data, saves, saves);  // Includes companion Headers.
  // ReXGlue omits the old username level when kernel.profile_root is set.
  copy(data, settings, "41560883/profile");
  copy(data, unlocks, unlocks);
  copy(data, scores, scores);
  copy(data, "41560883/imported_character_instruments.txt", "41560883/imported_character_instruments.txt");
  copy(data, "ghwor.toml", "ghwor.toml");
  copy(data.parent_path(), "ghwor_options.toml", "ghwor_options.toml");
  std::ofstream marker(stage / imported);
  marker << "Copied from RC3\n";
  marker.close();
  if (!marker) throw std::runtime_error("Cannot record the RC3 save import");
}
}  // namespace

Profile launch_profile(const fs::path& home) {
  UserService service;
  int user = -1;
  const int rc = sceUserServiceGetInitialUser(&user);
  if (rc != 0 || user <= 0 || user == 0xff) {
    char message[155];
    std::snprintf(message, sizeof(message),
                  "Cannot identify the PS5 player (0x%08X). Sign in and relaunch the game.", unsigned(rc));
    throw std::runtime_error(message);
  }
  char key[9];
  std::snprintf(key, sizeof(key), "%08X", unsigned(user));
  char label[64]{};
  std::string name;
  if (sceUserServiceGetUserName(user, label, sizeof(label)) == 0) {
    label[sizeof(label) - 1] = 0;
    name = label;
  }
  // The display name is cosmetic. Never derive a directory from it.
  if (name.empty() || std::any_of(name.begin(), name.end(), [](unsigned char c) {
        return c < 32 || c == 127 || c == '{' || c == '}';
      })) name = std::string("PS5 ") + key;
  return {user, name, home / "userdata/profiles" / key};
}

ProfileState prepare_profile(const Profile& profile, const std::function<bool()>& copy_shared) {
  const auto& root = profile.root;
  const auto profiles = root.parent_path();
  const auto data = profiles.parent_path();
  folder(data);
  folder(profiles);
  if (fs::is_symlink(root)) throw std::runtime_error("Linked PS5 profile: " + root.string());
  if (fs::is_directory(root)) return ProfileState::existing;
  if (fs::exists(root)) throw std::runtime_error("File occupies the PS5 profile: " + root.string());
  if (!unclaimed(profiles, data) || !copy_shared()) {
    folder(root);
    return ProfileState::created;
  }

  // Publish the files and claim marker together. Incomplete copies cannot
  // become live saves, even if setup was interrupted during the last run.
  fs::path stage;
  for (unsigned n = 0; ; ++n) {
    stage = profiles / (".import-" + root.filename().string() + "-" + std::to_string(n));
    if (fs::create_directory(stage)) break;
  }
  try {
    copy_legacy(data, stage);
    if (fs::exists(root) || fs::is_symlink(root)) throw std::runtime_error("PS5 profile already exists");
    fs::rename(stage, root);
  } catch (...) {
    std::error_code ignored;
    fs::remove_all(stage, ignored);
    throw;
  }
  return ProfileState::imported;
}
}  // namespace gh

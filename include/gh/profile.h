#pragma once

#include <filesystem>
#include <functional>
#include <string>

namespace gh {

// Resolve the PS5 launch user once. A pad change must never retarget live files.
struct Profile {
  int user;
  std::string name;
  std::filesystem::path root;

  std::filesystem::path options() const { return root / "ghwor_options.toml"; }
  std::filesystem::path config() const { return root / "ghwor.toml"; }
};

Profile launch_profile(const std::filesystem::path& home);
enum class ProfileState { existing, created, imported };
// Called before ReXGlue opens any settings or saves. The callback is used only
// for an unclaimed RC3 save and a PS5 user without an existing profile.
ProfileState prepare_profile(const Profile& profile, const std::function<bool()>& copy_shared);

}  // namespace gh

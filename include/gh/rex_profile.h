#pragma once

#include "gh/profile.h"
#include <rex/settings_registry.h>

namespace gh {
// Bind the two roots as a pair. The offline XUID within each profile stays
// unchanged, so an imported save can be loaded by the original game.
inline rex::Result<void> bind_profile(rex::SettingsRegistry& registry, const Profile& profile) {
  const auto shared = profile.root.parent_path().parent_path();
  constexpr auto lock = rex::SettingLayer::kLock;
  REX_TRY_VOID(registry.SetText(lock, "app.user_root", shared.native()));
  REX_TRY_VOID(registry.SetText(lock, "kernel.profile_root", profile.root.native()));
  return registry.SetText(lock, "kernel.profile_name", profile.name);
}
}  // namespace gh

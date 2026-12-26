#pragma once

#include "gh/profile.h"

#include <rex/module.h>
#include <rex/settings_registry.h>
#include <vector>

namespace gh {
void register_systems(std::vector<rex::IModule*>& modules);
rex::Result<void> configure_ps5(rex::SettingsRegistry& settings, const Profile& profile);
}  // namespace gh

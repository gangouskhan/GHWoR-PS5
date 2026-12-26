#include "gh/ps5_title.h"
#include "gh/render.h"
#include "gh/rex_guitar.h"
#include "gh/rex_profile.h"

#include <cerrno>
#include <cstdlib>
#include <filesystem>
#include <string_view>

// The desktop SDK loads modules by filename. On PS5 every module entry has
// its own link name, including the Vulkan provider backed by static RADV.
extern "C" {
rex::IModule* gh_rexfilesystem();
rex::IModule* gh_rexhid();
rex::IModule* gh_rexapu();
rex::IModule* gh_rexui();
rex::IModule* gh_rexgpu();
rex::IModule* gh_rexxam();
rex::IModule* gh_rexxbdm();
rex::IModule* gh_rexkernel();
rex::IModule* gh_rexgpu_xenos_vulkan();
}

namespace gh {
void register_systems(std::vector<rex::IModule*>& modules) {
  // Keep ReXGlue's normal connection order. Drivers follow their systems.
  modules.insert(modules.end(), {gh_rexfilesystem(), gh_rexhid(), gh_rexapu(),
      gh_rexui(), gh_rexgpu(), gh_rexxam(), gh_rexxbdm(), gh_rexkernel(),
      gh_rexgpu_xenos_vulkan(), guitar_module()});
}

rex::Result<void> configure_ps5(rex::SettingsRegistry& settings, const Profile& profile) {
  static constexpr char cache[] = "/data/ghwor/userdata/cache";
  std::error_code error;
  std::filesystem::create_directories(cache, error);
  if (error) {
    return rex::Err(rex::ErrorCategory::kIO, "Cannot create /data/ghwor/userdata/cache", error.value());
  }
  // RADV honors a title-supplied shader cache location before Vulkan starts.
  if (::setenv("MESA_SHADER_CACHE_DIR", cache, 1) != 0) {
    return rex::Err(rex::ErrorCategory::kIO, "Cannot set the shader cache directory", errno);
  }
  // A nonempty ReXGlue profile keeps saves, title settings and achievements
  // separate while the shared user_root still holds all installed tracklists.
  REX_TRY_VOID(bind_profile(settings, profile));
  // Keep the game's 720p coordinate system. Scale just the completed frame.
  const auto& graphics = render::selected();
  for (const auto* axis : {"gpu.resolution_scale_x", "gpu.resolution_scale_y"})
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kLock, axis, "1"));
  REX_TRY_VOID(settings.SetText(rex::SettingLayer::kLock, "ghwor.scene_every_frame",
                                graphics.full_scene ? "true" : "false"));
  if (graphics.full_scene)
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kLock, "ghwor.band_every_frame", "true"));
  if (graphics.fsr) {
    // Grain would be sharpened along with the notes. Skip the game's costly AO
    // passes and remove camera smear, retaining venue lighting and bloom.
    for (const auto* option : {"ghwor.fx_grain", "ghwor.fx_motion_blur", "ghwor.fx_ambient_occlusion"})
      REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, option, "false"));
  }
  // The Quest intro filled the 768-entry pool just before the first song.
  // Keep both desktop song-index defaults and allow explicit TOML overrides.
  REX_TRY_VOID(settings.SetText(rex::SettingLayer::kTitle, "ghwor.pool_counts",
                                "204:6400=20000,12:20000=60000,608:768=1536"));
  const auto config = profile.config();
  // Lock the paths before loading any user-supplied TOML.
  struct Option { std::string_view name, value; };
  const Option options[] = {
      {"title.game_root", "/data/ghwor/assets"},
      {"app.root", "/data/ghwor"},
      {"app.cache_root", cache},
      {"app.user_config_file", config.native()},
      {"app.config_file", "/data/ghwor/ghwor.toml"}, {"app.log_root", "/data/ghwor/logs"},
      {"gpu.driver", "vulkan"}, {"apu.driver", "prospero"}, {"ui.driver", "prospero"},
      {"hid.drivers", "guitar,prospero"}, {"hid.mnk_mode", "false"},
      {"kernel.online_play", "false"}, {"kernel.online_upnp", "false"},
      {"kernel.online_steam", "false"}, {"app.single_instance", ""},
  };
  for (const auto& [name, value] : options) {
    REX_TRY_VOID(settings.SetText(rex::SettingLayer::kLock, name, value));
  }
  return rex::Ok();
}
}  // namespace gh

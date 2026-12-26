#pragma once
#include "gh/render.h"
#include <filesystem>
#include <functional>
#include <optional>

namespace gh {
render::Mode read_graphics(const std::filesystem::path& root);
bool save_graphics(const std::filesystem::path& root, render::Mode mode);
std::optional<render::Mode> choose_graphics(int user, render::Mode initial,
                                            const std::function<void(render::Mode)>& show);
}  // namespace gh

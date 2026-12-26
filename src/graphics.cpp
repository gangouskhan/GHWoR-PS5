#include "gh/graphics.h"
#include <cstdio>
#include <string_view>
#include <unistd.h>

namespace gh {
render::Mode read_graphics(const std::filesystem::path& root) {
  auto* file = std::fopen((root / "graphics.txt").c_str(), "rb");
  if (file) {
    char data[32];
    const auto n = std::fread(data, 1, sizeof(data), file);
    std::fclose(file);
    std::string_view id(data, n);
    while (!id.empty() && (id.back() == '\n' || id.back() == '\r')) id.remove_suffix(1);
    for (unsigned i = 0; i < render::count; ++i)
      if (id == render::presets[i].id) return render::Mode(i);
  }
  return render::Mode::rhythm;
}
bool save_graphics(const std::filesystem::path& root, render::Mode mode) {
  if (unsigned(mode) >= render::count) return false;
  auto tmp = root / "graphics.txt.tmp";
  auto* file = std::fopen(tmp.c_str(), "wb");
  if (!file) return false;
  bool ok = std::fprintf(file, "%s\n", render::preset(mode).id) > 0;
  if (std::fclose(file) != 0) ok = false;
  if (ok && std::rename(tmp.c_str(), (root / "graphics.txt").c_str()) == 0) return true;
  ::unlink(tmp.c_str());
  return false;
}
}  // namespace gh

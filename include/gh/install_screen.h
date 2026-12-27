#pragma once

#include "gh/video.h"
#include "gh/render.h"

namespace gh {
namespace guitar { struct PanelState; }

// Single-threaded display for use before graphics runtime initialization.
class InstallScreen {
 public:
  bool open();
  Video& output() { return video_; }
  // A negative percentage hides the progress indicator.
  void show(const char* title, const char* detail, int percent, const char* hint);
  void graphics(render::Mode choice, render::Mode saved);
  void instrument(const guitar::PanelState& state);
  void close();
  ~InstallScreen() = default;

 private:
  void flip();
  Video video_;
};

}  // namespace gh

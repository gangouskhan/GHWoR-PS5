#pragma once

#include <stdint.h>

namespace gh {

// One display per application. Use all methods on the display thread.
class Video {
 public:
  static constexpr int width = 1920;
  static constexpr int height = 1080;

  Video() = default;
  ~Video() { close(); }
  Video(const Video&) = delete;
  Video& operator=(const Video&) = delete;

  // Zero on success. Returns a native error or negative errno on failure.
  int open() noexcept;
  // Writable 0xffRRGGBB, row-major, width pixels per row. Valid until close().
  uint32_t* pixels() const noexcept { return canvas_; }
  // Wait for this frame to reach the screen. On failure stop and close().
  int present() noexcept;
  void close() noexcept;

 private:
  int setup() noexcept;
  int wait_for_flip() noexcept;

  int handle_ = -1;
  intptr_t physical_ = -1;
  void* mapping_ = nullptr;
  void* queue_ = nullptr;
  uint32_t* canvas_ = nullptr;
  int64_t frame_ = 0;
  bool registered_ = false;
  bool pending_ = false;
};

}  // namespace gh

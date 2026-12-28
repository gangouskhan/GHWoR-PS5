#pragma once

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <span>
#include <stdexcept>
#include <utility>

#include <fcntl.h>
#include <unistd.h>

namespace gh::install {

// Each pack has a private staging folder. One installer runs at a time.
// Serialize the actual writes so producers can prepare files concurrently
// without hitting the storage queue together or double-counting write time.
struct ImportTraffic {
  uint64_t bytes = 0;
  std::chrono::steady_clock::duration writing{};
};

class ImportOutput {
 public:
  static constexpr size_t chunk = 8u << 20;
  explicit ImportOutput(const std::filesystem::path& path)
      : fd_(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0666)) {
    if (fd_ < 0) throw std::runtime_error("Cannot create " + path.filename().string() +
                                          ". Check storage and write access.");
  }

  ImportOutput(const ImportOutput&) = delete;
  ImportOutput& operator=(const ImportOutput&) = delete;
  ~ImportOutput() { if (fd_ >= 0) ::close(fd_); }

  static ImportTraffic traffic() {
    std::lock_guard lock(output_);
    return totals_;
  }

  void append(std::span<const uint8_t> data) {
    using Clock = std::chrono::steady_clock;
    std::lock_guard lock(output_);
    const auto start = Clock::now();
    while (!data.empty()) {
      const ssize_t n = ::write(fd_, data.data(), std::min(data.size(), chunk));
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) throw std::runtime_error("Write failed. Check free space.");
      totals_.bytes += n;
      data = data.subspan(static_cast<size_t>(n));
    }
    totals_.writing += Clock::now() - start;
  }

  void finish() {
    if (::close(std::exchange(fd_, -1)) != 0)
      throw std::runtime_error("Cannot finish writing. Check free space.");
  }

 private:
  int fd_;
  inline static std::mutex output_;
  inline static ImportTraffic totals_;
};

inline void write_import(const std::filesystem::path& path, std::span<const uint8_t> data) {
  ImportOutput out(path);
  out.append(data);
  out.finish();
}

}  // namespace gh::install

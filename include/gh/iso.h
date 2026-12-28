// Adapted from GXNova Launcher's src/services/iso reader for PS5 and Linux.
// Includes code from GXNova Launcher, Copyright (c) 2026 Gustavo Garcia and the GXNova Launcher contributors: https://github.com/ElGuslml/GXNovaLauncher
// GPL-3.0-only with GXNova Launcher's additional terms.

// Xbox 360 XDVDFS partition reader for full disc images and trimmed XISOs.

#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace iso {

struct File {
  std::string path;  // relative, '/' separators, UTF-8 (XDVDFS names are 8-bit)
  uint64_t offset;   // in the image file
  uint64_t size;
};

struct Image {
  uint64_t partition = 0;  // where the game partition starts in the image file
  std::vector<std::string> directories;
  std::vector<File> files;
  uint64_t total_bytes = 0;
};

// Keep one handle open for an import. Reads are position-independent, so
// parallel transfers cannot move another file's cursor.
class Reader {
 public:
  explicit Reader(const std::filesystem::path& path);
  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;
  ~Reader();

  bool ok() const { return fd_ >= 0; }
  bool Contains(uint64_t offset, uint64_t length) const;
  bool Read(uint64_t offset, void* out, size_t length) const;
  bool ReadFile(const File& file, std::vector<uint8_t>& out) const;

 private:
  int fd_ = -1;
  uint64_t size_ = 0;
};

enum class Status {
  kOk,
  kCannotOpen,  // the file cannot be opened or read
  kNotXdvdfs,   // no game partition: not an Xbox (360) disc image
  kDamaged,     // a partition whose directories or files do not fit in the image, or unsafe names
};

// Reads the image's directory tree. On failure the image is empty.
Status Read(const std::filesystem::path& path, Image& image);

// Reads just the top-level index for disc identification. Always use Read()
// before extracting or converting any content.
Status ReadRoot(const std::filesystem::path& path, Image& image);

// Reads one file into memory, with a 256 MiB limit. On failure out is empty.
bool ReadFile(const std::filesystem::path& path, const File& file, std::vector<uint8_t>& out);

// CRC-32 (IEEE), as the game checks its executable (src/startup.cpp).
uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc = 0);

// The title ID in an XEX2 executable's execution info, or 0.
uint32_t XexTitleId(const std::vector<uint8_t>& xex);

}  // namespace iso

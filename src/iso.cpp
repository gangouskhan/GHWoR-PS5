// Adapted from GXNova Launcher's src/services/iso reader for PS5 and Linux.
// Includes code from GXNova Launcher, Copyright (c) 2026 Gustavo Garcia and the GXNova Launcher contributors: https://github.com/ElGuslml/GXNovaLauncher
// GPL-3.0-only with GXNova Launcher's additional terms.

// XDVDFS layout used by the launcher.
// - The game partition starts at 0x18300000 (XGD1), 0xFD90000 (XGD2) or 0x2080000 (XGD3)
//   in a full image and at 0 in a trimmed one.
// - The volume descriptor in sector 32 contains "MICROSOFT*XBOX*MEDIA" at the start and at 0x7EC.
//   The root directory's sector and size are two little-endian u32 fields at 0x14.
// - Each directory is a binary tree. Entries start with u16 left and right links in 4-byte units
//   (zero means absent), followed by u32 start sector, u32 size, u8 attributes (0x10 = directory),
//   u8 name length, and the name. Both links set to 0xFFFF indicate padding.

#include "gh/iso.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <set>
#include <utility>

#include <sys/stat.h>
#include <unistd.h>

namespace iso {
namespace {

constexpr uint64_t kSector = 2048;
constexpr char kMagic[] = "MICROSOFT*XBOX*MEDIA";
constexpr uint64_t kPartitions[] = {0, 0xFD90000, 0x2080000, 0x18300000};
constexpr int kMaxDepth = 32;
constexpr size_t kMaxEntries = 100000;
constexpr uint32_t kMaxDirectorySize = 64 * 1024 * 1024;
constexpr size_t kEntryHeader = 14;
// Child links have 16 bits in units of four bytes. A directory can have
// trailing padding. No reachable record can extend past this point.
constexpr size_t kDirectoryWindow = 0xffffu * 4 + kEntryHeader + 255;
constexpr size_t kMaxFilename = 255;
constexpr size_t kMaxPath = 1023;
constexpr uint64_t kMaxReadFile = 256u * 1024 * 1024;

static_assert(sizeof(off_t) >= 8, "XGD images require 64-bit file offsets");

class Reader {
 public:
  explicit Reader(const std::filesystem::path& path) {
    if (path.native().find('\0') != std::string::npos) return;
    stream_ = std::fopen(path.c_str(), "rb");
    if (!stream_) return;
    struct stat info {};
    if (fstat(fileno(stream_), &info) != 0 || !S_ISREG(info.st_mode) || info.st_size < 0) {
      std::fclose(stream_);
      stream_ = nullptr;
      return;
    }
    size_ = static_cast<uint64_t>(info.st_size);
  }

  Reader(const Reader&) = delete;
  Reader& operator=(const Reader&) = delete;

  ~Reader() {
    if (stream_) std::fclose(stream_);
  }

  bool ok() const { return stream_ != nullptr; }
  bool Contains(uint64_t offset, uint64_t length) const {
    return offset <= size_ && length <= size_ - offset;
  }

  bool Read(uint64_t offset, void* out, size_t length) {
    if (!Contains(offset, length)) return false;
    if (length == 0) return true;
    if (fseeko(stream_, static_cast<off_t>(offset), SEEK_SET) != 0) return false;
    return std::fread(out, 1, length, stream_) == length;
  }

 private:
  FILE* stream_ = nullptr;
  uint64_t size_ = 0;
};

uint16_t U16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
uint32_t U32(const uint8_t* p) {
  return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}
uint32_t BigU32(const uint8_t* p) {
  return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

// Preserve spelling in UTF-8 paths. Use a separate Latin-1 case-folded key
// for sibling uniqueness, independent of the console's active locale.
bool DecodeName(const uint8_t* raw, size_t length, std::string& name, std::string& key) {
  if (length == 0 || raw[length - 1] == ' ' || raw[length - 1] == '.') return false;
  for (size_t i = 0; i < length; ++i) {
    uint8_t c = raw[i];
    if (c < 0x20 || c == 0x7f || std::strchr("<>:\"/\\|?*", c)) return false;
    if (c < 0x80) {
      name += char(c);
    } else {
      name += char(0xC0 | (c >> 6));
      name += char(0x80 | (c & 0x3F));
    }
    if ((c >= 'A' && c <= 'Z') || (c >= 0xC0 && c <= 0xD6) || (c >= 0xD8 && c <= 0xDE)) {
      c += 0x20;
    }
    if (c == 0xDF) key += "ss";
    else key += char(c);
  }
  return name.size() <= kMaxFilename;
}

struct Walk {
  Reader& reader;
  Image& image;
  std::map<uint64_t, uint64_t> directories;
  bool root_only;

  // A nonempty directory gets a unique, non-overlapping region of the
  // partition. A previously visited region would create a cycle or alias.
  bool Claim(uint64_t begin, uint64_t end) {
    auto next = directories.lower_bound(begin);
    if (next != directories.end() && next->first < end) return false;
    if (next != directories.begin() && std::prev(next)->second > begin) return false;
    directories.emplace_hint(next, begin, end);
    return true;
  }

  Status Directory(uint32_t sector, uint32_t size, const std::string& prefix, int depth) {
    const uint64_t begin = image.partition + uint64_t(sector) * kSector;
    if (depth > kMaxDepth || size > kMaxDirectorySize || !reader.Contains(begin, size)) {
      return Status::kDamaged;
    }
    if (size == 0) return Status::kOk;
    if (!Claim(begin, begin + size)) return Status::kDamaged;

    std::vector<uint8_t> data(std::min<size_t>(size, kDirectoryWindow));
    if (!reader.Read(begin, data.data(), data.size())) return Status::kCannotOpen;

    std::vector<size_t> pending = {0};
    std::vector<bool> occupied((data.size() + 3) / 4);
    std::set<std::string> names;
    while (!pending.empty()) {
      const size_t offset = pending.back();
      pending.pop_back();
      if (offset + kEntryHeader > data.size()) return Status::kDamaged;
      const uint8_t* e = data.data() + offset;
      const uint16_t left = U16(e);
      const uint16_t right = U16(e + 2);
      if (left == 0xFFFF && right == 0xFFFF) {
        // Only an empty tree can have a reachable padding marker.
        return offset == 0 ? Status::kOk : Status::kDamaged;
      }
      const uint32_t start = U32(e + 4);
      const uint32_t length = U32(e + 8);
      const uint8_t name_length = e[13];
      const size_t end = offset + kEntryHeader + name_length;
      if (end > data.size() || image.files.size() + image.directories.size() >= kMaxEntries) {
        return Status::kDamaged;
      }
      // Reject shared children, link cycles and links into an existing name.
      for (size_t pos = offset / 4; pos < (end + 3) / 4; ++pos) {
        if (occupied[pos]) return Status::kDamaged;
        occupied[pos] = true;
      }

      std::string name, key;
      if (!DecodeName(e + kEntryHeader, name_length, name, key) ||
          prefix.size() + name.size() > kMaxPath || !names.insert(std::move(key)).second) {
        return Status::kDamaged;
      }
      if (left) pending.push_back(size_t(left) * 4);
      if (right) pending.push_back(size_t(right) * 4);
      std::string path = prefix + name;
      if (e[12] & 0x10) {
        if (root_only) continue;
        image.directories.push_back(path);
        const Status status = Directory(start, length, path + "/", depth + 1);
        if (status != Status::kOk) return status;
      } else {
        const uint64_t file_offset = image.partition + uint64_t(start) * kSector;
        if (!reader.Contains(file_offset, length)) return Status::kDamaged;
        image.files.push_back({std::move(path), file_offset, length});
        image.total_bytes += length;
      }
    }
    return Status::kOk;
  }
};

Status ReadIndex(const std::filesystem::path& path, Image& image, bool root_only) {
  image = {};
  Reader reader(path);
  if (!reader.ok()) return Status::kCannotOpen;
  for (uint64_t partition : kPartitions) {
    std::array<uint8_t, kSector> volume;
    const uint64_t offset = partition + 32 * kSector;
    if (!reader.Contains(offset, volume.size())) continue;
    if (!reader.Read(offset, volume.data(), volume.size())) return Status::kCannotOpen;
    if (std::memcmp(volume.data(), kMagic, 20) != 0 ||
        std::memcmp(volume.data() + 0x7EC, kMagic, 20) != 0) continue;
    Image candidate;
    candidate.partition = partition;
    Walk walk{reader, candidate, {}, root_only};
    const Status status = walk.Directory(U32(volume.data() + 0x14), U32(volume.data() + 0x18), "", 0);
    if (status != Status::kOk) return status;
    if (candidate.files.empty()) return Status::kDamaged;
    image = std::move(candidate);
    return Status::kOk;
  }
  return Status::kNotXdvdfs;
}

}  // namespace

Status Read(const std::filesystem::path& path, Image& image) {
  return ReadIndex(path, image, false);
}

Status ReadRoot(const std::filesystem::path& path, Image& image) {
  return ReadIndex(path, image, true);
}

bool ReadFile(const std::filesystem::path& path, const File& file, std::vector<uint8_t>& out) {
  out.clear();
  Reader reader(path);
  if (!reader.ok() || file.size > kMaxReadFile || !reader.Contains(file.offset, file.size)) return false;
  out.resize(static_cast<size_t>(file.size));
  if (reader.Read(file.offset, out.data(), out.size())) return true;
  out.clear();
  return false;
}

uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc) {
  static const std::array<uint32_t, 256> table = [] {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  crc = ~crc;
  for (size_t i = 0; i < size; ++i) crc = table[(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
  return ~crc;
}

uint32_t XexTitleId(const std::vector<uint8_t>& xex) {
  // The optional XEX2 headers are big-endian key/value pairs. The fourth
  // word of the execution info at key 0x00040006 contains the title ID.
  if (xex.size() < 0x18 || std::memcmp(xex.data(), "XEX2", 4) != 0) return 0;
  const size_t count = BigU32(xex.data() + 0x14);
  if (count > (xex.size() - 0x18) / 8) return 0;
  const size_t table_end = 0x18 + count * 8;
  for (size_t pos = 0x18; pos < table_end; pos += 8) {
    const uint8_t* header = xex.data() + pos;
    if (BigU32(header) == 0x00040006) {
      const size_t at = BigU32(header + 4);
      if (at < table_end || at > xex.size() - 16) return 0;
      return BigU32(xex.data() + at + 12);
    }
  }
  return 0;
}

}  // namespace iso

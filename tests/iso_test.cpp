#include "gh/iso.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>
#include <utility>
#include <unistd.h>

namespace {

#define CHECK(expr) do { \
  if (!(expr)) { \
    std::fprintf(stderr, "ISO test failed on line %d: %s\n", __LINE__, #expr); \
    std::abort(); \
  } \
} while (false)

using Sector = std::array<uint8_t, 2048>;
constexpr size_t kSector = 2048;
constexpr uint32_t kRoot = 34;
constexpr uint32_t kFolder = 35;
constexpr uint32_t kContent = 36;

void Little(uint8_t* p, uint32_t n) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(n >> (8 * i));
}

void Big(uint8_t* p, uint32_t n) {
  for (int i = 0; i < 4; ++i) p[i] = static_cast<uint8_t>(n >> (24 - 8 * i));
}

// Entries and the test-only executable header are generated from scratch.
void Entry(Sector& sector, size_t pos, std::string_view name, uint32_t start,
           uint32_t size, bool dir = false, uint16_t left = 0, uint16_t right = 0) {
  CHECK(name.size() <= 255 && pos + 14 + name.size() <= sector.size());
  uint8_t* entry = sector.data() + pos;
  Little(entry, uint32_t(left) | (uint32_t(right) << 16));
  Little(entry + 4, start);
  Little(entry + 8, size);
  entry[12] = dir ? 0x10 : 0;
  entry[13] = static_cast<uint8_t>(name.size());
  if (name.size()) std::memcpy(entry + 14, name.data(), name.size());
}

std::vector<uint8_t> Header() {
  std::vector<uint8_t> xex(64);
  std::memcpy(xex.data(), "XEX2", 4);
  Big(xex.data() + 0x14, 2);
  Big(xex.data() + 0x18, 0x10001);
  Big(xex.data() + 0x20, 0x40006);
  Big(xex.data() + 0x24, 0x28);
  Big(xex.data() + 0x34, 0x1234abcd);
  return xex;
}

struct Fixture {
  explicit Fixture(uint64_t partition = 0) : partition(partition) {
    CHECK(fd >= 0);
    std::memcpy(volume.data(), "MICROSOFT*XBOX*MEDIA", 20);
    std::memcpy(volume.data() + 0x7ec, "MICROSOFT*XBOX*MEDIA", 20);
    Little(volume.data() + 0x14, kRoot);
    Little(volume.data() + 0x18, kSector);
    Write(32, volume);
    CHECK(ftruncate(fd, static_cast<off_t>(partition + (kContent + 1) * kSector)) == 0);
  }

  ~Fixture() {
    close(fd);
    unlink(path);
  }

  template <class Buffer>
  void Write(uint32_t sector, const Buffer& data) {
    const auto at = static_cast<off_t>(partition + uint64_t(sector) * kSector);
    CHECK(pwrite(fd, data.data(), data.size(), at) == static_cast<ssize_t>(data.size()));
  }

  void Damaged(const Sector& root) {
    Write(kRoot, root);
    iso::Image output;
    output.files.push_back({"old", 0, 5});
    output.total_bytes = 5;
    CHECK(iso::Read(path, output) == iso::Status::kDamaged);
    CHECK(output.files.empty() && output.directories.empty() && !output.total_bytes && !output.partition);
  }

  char path[40] = "/tmp/gh-xdvdfs-test-XXXXXX";
  int fd = mkstemp(path);
  uint64_t partition;
  Sector volume{};
};

void CheckImages() {
  for (const uint64_t partition : {0, 0xfd90000, 0x2080000, 0x18300000}) {
    Fixture f(partition);
    Sector root{}, folder{};
    // Exercise a 64-bit seek with a sparse hole on the trimmed image.
    const uint32_t at = partition == 0 ? 0x200003 : kContent + 1;
    Entry(root, 0, "Data", kFolder, kSector, true, 8, 16);
    Entry(root, 32, "Blank", 0, 0, true);
    Entry(root, 64, "Default.XEX", kContent, 64);
    Entry(folder, 0, "Caf\xe9.txt", at, 9);
    f.Write(kRoot, root);
    f.Write(kFolder, folder);
    f.Write(kContent, Header());
    f.Write(at, std::string_view("123456789"));

    iso::Image image;
    CHECK(iso::ReadRoot(f.path, image) == iso::Status::kOk);
    CHECK(image.partition == partition && image.total_bytes == 64);
    CHECK(image.directories.empty() && image.files.size() == 1);
    CHECK(image.files.front().path == "Default.XEX");
    CHECK(iso::Read(f.path, image) == iso::Status::kOk);
    CHECK(image.partition == partition && image.total_bytes == 73);
    CHECK(image.directories.size() == 2 && image.directories[0] == "Data" && image.directories[1] == "Blank");
    CHECK(image.files.size() == 2);
    std::vector<uint8_t> bytes;
    for (const auto& file : image.files) {
      CHECK(iso::ReadFile(f.path, file, bytes));
      if (file.path == "Default.XEX") {
        CHECK(bytes == Header() && iso::XexTitleId(bytes) == 0x1234abcd);
      } else {
        CHECK(file.path == "Data/Caf\xc3\xa9.txt");
        CHECK(file.offset == partition + uint64_t(at) * kSector && file.size == 9);
        CHECK(bytes.size() == 9 && iso::Crc32(bytes.data(), bytes.size()) == 0xcbf43926);
        CHECK(iso::Crc32(bytes.data() + 3, 6, iso::Crc32(bytes.data(), 3)) == 0xcbf43926);
      }
    }

    const uint64_t eof = partition + uint64_t(at) * kSector + 9;
    CHECK(iso::ReadFile(f.path, {"", eof, 0}, bytes) && bytes.empty());
    CHECK(!iso::ReadFile(f.path, {"", eof - 1, 2}, bytes));
    CHECK(!iso::ReadFile(f.path, {"", UINT64_MAX, 2}, bytes));
    CHECK(!iso::ReadFile(f.path, {"", 0, 256u * 1024 * 1024 + 1}, bytes));
    CHECK(bytes.empty());
    f.volume[0x7ec] = 0;
    f.Write(32, f.volume);
    CHECK(iso::Read(f.path, image) == iso::Status::kNotXdvdfs && image.files.empty());
  }
}

void CheckPaths() {
  Fixture f;
  for (const std::string& bad : std::vector<std::string>{
           "", ".", "..", "../abc", "/abs", "a/b", "a\\b", "C:bad", "a.", "a ", "ab\ncd",
           std::string("a\0b", 3), std::string(128, '\xe9')}) {
    Sector root{};
    Entry(root, 0, bad, kContent, 1);
    f.Damaged(root);
    Entry(root, 0, bad, 0, 0, true, 0, 96);
    Entry(root, 384, "ordinary", kContent, 1);
    f.Damaged(root);
  }
  for (const auto& names : std::vector<std::pair<std::string, std::string>>{
           {"Foo", "Foo"}, {"Default.xex", "DEFAULT.XEX"}, {"Caf\xe9", "CAF\xc9"}, {"\xdf", "SS"}}) {
    Sector root{};
    Entry(root, 0, names.first, kContent, 1, false, 0, 8);
    Entry(root, 32, names.second, kContent, 1);
    f.Damaged(root);
    Entry(root, 32, names.second, 0, 0, true);
    f.Damaged(root);
  }
}

void CheckTree() {
  Fixture f;
  Sector root{};
  Entry(root, 0, "first", kContent, 1, false, 8, 8);
  Entry(root, 32, "child", kContent, 1);
  f.Damaged(root);  // shared child
  Entry(root, 0, "first", kContent, 1, false, 8);
  Entry(root, 32, "child", kContent, 1, false, 8);
  f.Damaged(root);  // child links to itself
  Entry(root, 0, "first", kContent, 1, false, 512);
  f.Damaged(root);  // outside directory
  Entry(root, 0, "first", kContent, 1, false, 508);
  root[2032 + 13] = 4;
  f.Damaged(root);  // name truncated
  Entry(root, 0, "first", kContent, 1, false, 8);
  Little(root.data() + 32, 0xffffffffu);
  f.Damaged(root);  // child points at padding
  Entry(root, 0, "folder", kRoot, kSector, true);
  f.Damaged(root);  // parent recursion
  Entry(root, 0, "folder", kFolder, kSector, true, 8);
  Entry(root, 32, "alias", kFolder, kSector, true);
  Sector padded;
  padded.fill(0xff);
  f.Write(kFolder, padded);
  f.Damaged(root);  // two directories in one extent
  Entry(root, 0, "folder", UINT32_MAX, 1, true);
  f.Damaged(root);
  Entry(root, 0, "file", kContent, kSector + 1);
  f.Damaged(root);
  Entry(root, 0, "file", UINT32_MAX, UINT32_MAX);
  f.Damaged(root);
  f.Damaged(padded);  // an entirely empty partition
  Little(f.volume.data() + 0x18, 13);
  f.Write(32, f.volume);
  f.Damaged(root);
}

void CheckLimits() {
  for (const unsigned depth : {4, 32, 33}) {
    Fixture f;
    const std::string name(depth == 4 ? 255 : 1, 'a');
    for (unsigned i = 0; i < depth; ++i) {
      Sector dir{};
      Entry(dir, 0, name, kRoot + i + 1, kSector, true);
      f.Write(kRoot + i, dir);
    }
    Sector leaf{};
    Entry(leaf, 0, "item", 0, 0);
    f.Write(kRoot + depth, leaf);
    iso::Image image;
    const auto status = iso::Read(f.path, image);
    if (depth == 32) {
      CHECK(status == iso::Status::kOk && image.directories.size() == depth && image.files.size() == 1);
    } else {
      CHECK(status == iso::Status::kDamaged && image.directories.empty());
    }
  }
}

void CheckHeader() {
  auto xex = Header();
  CHECK(iso::Crc32(nullptr, 0) == 0);
  CHECK(iso::XexTitleId(xex) == 0x1234abcd);
  for (size_t n = 0; n < 0x38; ++n) {
    CHECK(iso::XexTitleId({xex.begin(), xex.begin() + n}) == 0);
  }
  Big(xex.data() + 0x24, UINT32_MAX);
  CHECK(iso::XexTitleId(xex) == 0);
  Big(xex.data() + 0x24, 0x14);
  CHECK(iso::XexTitleId(xex) == 0);
  xex = Header();
  Big(xex.data() + 0x14, UINT32_MAX);
  CHECK(iso::XexTitleId(xex) == 0);
  xex = Header();
  Big(xex.data() + 0x20, 0);
  CHECK(iso::XexTitleId(xex) == 0);
  xex = Header();
  xex[3] = '1';
  CHECK(iso::XexTitleId(xex) == 0);
}

}  // namespace

int main() {
  iso::Image image;
  CHECK(iso::Read("", image) == iso::Status::kCannotOpen);
  CheckImages();
  CheckPaths();
  CheckTree();
  CheckLimits();
  CheckHeader();
  std::puts("XDVDFS reader tests passed");
}

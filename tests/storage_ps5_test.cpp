// Reproduce a working boot.log with EPERM from the directory metadata query.
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fcntl.h>
#include <fstream>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

namespace fs = std::filesystem;
extern "C" int __wrap_lstat(const char*, struct stat*);
namespace {
int root_fd = -1, last_fd = -1, attempts = 0, denied = EPERM, trace = 0;
bool block_read = false;
}

extern "C" int sceKernelDebugOutText(int, const char*) { ++trace; return 0; }
extern "C" int __real_lstat(const char* path, struct stat* result) {
  if (denied) { errno = denied; return -1; }
  return fstatat(root_fd, path + 1, result, AT_SYMLINK_NOFOLLOW);
}
extern "C" int __wrap_open(const char* path, int flags, ...) {
  assert(std::string_view(path).starts_with("/data/ghwor"));
  assert((flags & O_NOFOLLOW) && (flags & O_ACCMODE) == O_RDONLY);
  assert(!(flags & (O_CREAT | O_TRUNC | O_APPEND)));
  ++attempts;
  if (block_read) { errno = EACCES; return -1; }
  return last_fd = openat(root_fd, path + 1, flags);
}

int main() {
  char name[] = "/tmp/ghwor-storage-XXXXXX";
  assert(mkdtemp(name));
  const fs::path root(name), home = root / "data/ghwor";
  fs::create_directories(home / "logs");
  fs::create_directories(home / "isos");
  std::ofstream(home / "logs/boot.log") << "Scanning";
  std::ofstream(home / "isos/mock.iso") << "test";
  fs::create_directory_symlink(home / "logs", home / "linked");
  root_fd = openat(AT_FDCWD, name, O_RDONLY | O_DIRECTORY);
  assert(root_fd >= 0);
  struct stat info{};
  assert(__real_lstat("/data/ghwor", &info) == -1 && errno == EPERM);
  assert(__wrap_lstat("/data/ghwor", &info) == 0 && S_ISDIR(info.st_mode));
  assert(trace == 1 && attempts == 1);
  assert(fcntl(last_fd, F_GETFD) == -1 && errno == EBADF);
  assert(__wrap_lstat("/data/ghwor/isos", &info) == 0 && S_ISDIR(info.st_mode));
  assert(__wrap_lstat("/data/ghwor/isos/mock.iso", &info) == 0 && info.st_size == 4);
  assert(__wrap_lstat("/data/ghwor/.install", &info) == -1 && errno == ENOENT);
  assert(__wrap_lstat("/data/ghwor/linked", &info) == -1 && errno == ELOOP);
  block_read = true;
  assert(__wrap_lstat("/data/ghwor/isos", &info) == -1 && errno == EACCES);
  const int tries = attempts;
  for (const auto* path : {"/data/ghwor-other", "/data/ghwor/../other", "/data/ghwor/..", "/app0"})
    assert(__wrap_lstat(path, &info) == -1 && errno == EPERM);
  denied = EACCES;
  assert(__wrap_lstat("/data/ghwor/isos", &info) == -1 && errno == EACCES);
  denied = 0;
  assert(__wrap_lstat("/data/ghwor/linked", &info) == 0 && S_ISLNK(info.st_mode));
  assert(attempts == tries && fs::file_size(home / "logs/boot.log") == 8);
  close(root_fd);
  fs::remove_all(root);
  std::puts("EPERM metadata, readable directories, missing files, links and denied reads passed.");
}

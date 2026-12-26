// libc++ uses lstat for symlink_status, even on directories that the app
// has already opened. Some native titles can read the directory but get
// EPERM for that metadata request. Only inspect a descriptor we can open.
#include <cerrno>
#include <fcntl.h>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>

extern "C" int __real_lstat(const char*, struct stat*);
extern "C" int sceKernelDebugOutText(int, const char*);

namespace {
bool title_data(std::string_view path) {
  if (path == "/data/ghwor") return true;
  return path.starts_with("/data/ghwor/") && !path.ends_with("/..") &&
         path.find("/../") == std::string_view::npos;
}
}  // namespace

extern "C" int __wrap_lstat(const char* path, struct stat* out) {
  const int previous = errno;
  const int rc = __real_lstat(path, out);
  if (rc == 0 || errno != EPERM || !path || !out || !title_data(path)) return rc;

  // Never replace lstat with stat: that would follow a link in the installer
  // or the save importer. Do not write, create, or open a link target.
  if (std::string_view(path) == "/data/ghwor")
    sceKernelDebugOutText(0, "[GHWoR] lstat denied on data folder, checking read-only descriptor\n");
  const int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK);
  if (fd < 0) return -1;
  const int result = fstat(fd, out);
  const int saved = result == 0 ? previous : errno;
  close(fd);
  errno = saved;
  return result;
}

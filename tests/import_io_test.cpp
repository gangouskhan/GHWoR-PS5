// Synthetic transfers only. Drive the same staged writer and workers as Disc Setup.
#include "gh/import_io.h"
#include "gh/iso.h"
#include "gh/song_jobs.h"

#include <array>
#include <atomic>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <latch>
#include <string_view>
#include <vector>

using namespace gh::install;
namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

#ifdef GH_TEST_PARTIAL_IO
enum class Fault { none, partial, interrupted, full, finish };
static thread_local Fault fault{};
extern "C" ssize_t __real_write(int, const void*, size_t);
extern "C" ssize_t __real_pread(int, void*, size_t, off_t);
extern "C" int __real_close(int);
extern "C" ssize_t __wrap_write(int fd, const void* p, size_t n) {
  if (fault == Fault::full) { errno = ENOSPC; return -1; }
  if (fault == Fault::interrupted) { fault = Fault::partial; errno = EINTR; return -1; }
  return __real_write(fd, p, fault == Fault::partial ? std::min<size_t>(n, 8191) : n);
}
extern "C" ssize_t __wrap_pread(int fd, void* p, size_t n, off_t at) {
  if (fault == Fault::interrupted) { fault = Fault::partial; errno = EINTR; return -1; }
  return __real_pread(fd, p, fault == Fault::partial ? std::min<size_t>(n, 4093) : n, at);
}
extern "C" int __wrap_close(int fd) {
  int rc = __real_close(fd);
  if (fault == Fault::finish) { errno = EIO; return -1; }
  return rc;
}
#endif

namespace {
void test_workers(unsigned count) {
  const auto owner = std::this_thread::get_id();
  SongJobs jobs(count);
  for (int pass = 0; pass < 100; ++pass) {
    std::array<std::atomic<int>, 4> calls{};
    int charts = 0;
    const auto bytes = jobs.run([&] {
      assert(std::this_thread::get_id() == owner);
      ++charts;
    }, [&](std::string_view part, uint64_t& done) {
      assert((std::this_thread::get_id() != owner) == bool(count));
      const auto i = part == "1" ? 0 : part == "2" ? 1 : part == "3" ? 2 : 3;
      if (i == 3) assert(part == "preview");
      ++calls[i];
      done += i + 1;
    });
    assert(charts == 1 && bytes == 10);
    for (auto& n : calls) assert(n == 1);
  }
}

void test_failure() {
  SongJobs jobs(2);
  // Make sure both workers own a job when one job or the chart fails.
  for (const bool fail_chart : {false, true}) {
    std::latch started(2), go(1);
    std::atomic<int> completed{};
    try {
      jobs.run([&] {
        started.wait();
        go.count_down();
        if (fail_chart) throw std::runtime_error("chart");
      }, [&](std::string_view part, uint64_t&) {
        if (part == "1" || part == "2") started.count_down();
        go.wait();
        if (!fail_chart && part == "1") throw std::runtime_error("file");
        ++completed;
      });
      assert(false);
    } catch (const std::runtime_error& e) {
      assert(std::string_view(e.what()) == (fail_chart ? "chart" : "file"));
      assert(completed >= (fail_chart ? 2 : 1));
    }
    assert(jobs.run([] {}, [](const char*, uint64_t& n) { ++n; }) == 4);
  }
}

void test_transfers(const fs::path& dir) {
  Bytes data(ImportOutput::chunk + 3793);
  for (size_t i = 0; i < data.size(); ++i) data[i] = (i ^ (i >> 13)) & 255;
  const auto file = dir / "test.iso";
  const auto before = ImportOutput::traffic();
#ifdef GH_TEST_PARTIAL_IO
  fault = Fault::interrupted;
#endif
  write_import(file, data);
  assert(ImportOutput::traffic().bytes - before.bytes == data.size());
  iso::Reader reader(file);
  Bytes check;
#ifdef GH_TEST_PARTIAL_IO
  assert(fault == Fault::partial);
  fault = Fault::interrupted;
#endif
  assert(reader.ReadFile({"", 0, data.size()}, check) && check == data);
#ifdef GH_TEST_PARTIAL_IO
  assert(fault == Fault::partial);
  for (Fault f : {Fault::full, Fault::finish}) {
    fault = f;
    try {
      write_import(dir / "error", std::span(data).first(128));
      assert(false);
    } catch (const std::runtime_error&) {}
  }
  fault = Fault::none;
#endif
  fs::create_symlink(file, dir / "link");
  try {
    write_import(dir / "link", {});
    assert(false);
  } catch (const std::runtime_error&) {}
  assert(fs::file_size(file) == data.size());
  // Hold the original descriptor across a rename. Each transfer has its
  // own offset, even while the caller reads a different range.
  fs::rename(file, dir / "original");
  write_import(file, {});
  auto range = [&](size_t start) {
    for (int n = 0; n < 64; ++n) {
      Bytes bytes;
      assert(reader.ReadFile({"", start, 50001}, bytes));
      assert(std::equal(bytes.begin(), bytes.end(), data.begin() + start));
      start += 109;
    }
  };
  SongJobs jobs(2);
  jobs.run([&] { range(0); }, [&](const char* part, uint64_t&) { range(*part * 50000); });
  fs::resize_file(dir / "original", 100);
  assert(!reader.ReadFile({"", 0, 1024}, check) && check.empty());
}
}  // namespace

int main() {
  char path[] = "/tmp/ghwor-import-XXXXXX";
  assert(mkdtemp(path));
  test_transfers(path);
  fs::remove_all(path);
  for (unsigned n : {0, 1, 2}) test_workers(n);
  test_failure();
  std::puts("Parallel import, serial fallback, worker failures and staged I/O passed.");
}

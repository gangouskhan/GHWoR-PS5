#pragma once

#include <algorithm>
#include <array>
#include <condition_variable>
#include <cstdint>
#include <exception>
#include <functional>
#include <mutex>
#include <new>
#include <system_error>
#include <thread>

namespace launcher { class SourceFiles; }

namespace gh::install {

unsigned song_workers(const launcher::SourceFiles& source);

// Keep the chart, animation caches, index and progress callbacks on the
// installer thread. Only independent output files for this song can overlap.
class SongJobs {
 public:
  using Part = std::function<void(const char*, uint64_t&)>;

  explicit SongJobs(unsigned limit) {
    for (unsigned i = 0; i < std::min<unsigned>(limit, workers_.size()); ++i) {
      try {
        workers_[i] = std::thread([this] { worker(); });
      } catch (const std::system_error&) {
        break;  // One worker, or the original serial import, is sufficient.
      } catch (const std::bad_alloc&) {
        break;
      }
    }
  }

  ~SongJobs() {
    {
      std::lock_guard lock(mutex_);
      stop_ = true;
    }
    ready_.notify_all();
    for (auto& t : workers_) if (t.joinable()) t.join();
  }

  // Borrow both callbacks only for this call. Drain in-flight writes even
  // on error before the installer can remove the staging folder.
  template<class Chart>
  uint64_t run(Chart&& chart, const Part& part) {
    if (!workers_[0].joinable()) {
      chart();
      uint64_t bytes = 0;
      for (const auto* name : parts_) part(name, bytes);
      return bytes;
    }
    {
      std::lock_guard lock(mutex_);
      part_ = &part;
      bytes_ = 0;
      error_ = nullptr;
      next_ = 0;
    }
    ready_.notify_all();
    try {
      chart();
    } catch (...) {
      std::lock_guard lock(mutex_);
      error_ = std::current_exception();
      next_ = parts_.size();
    }
    std::unique_lock lock(mutex_);
    done_.wait(lock, [&] { return next_ == parts_.size() && !active_; });
    part_ = nullptr;
    if (error_) std::rethrow_exception(error_);
    return bytes_;
  }

 private:
  void worker() {
    std::unique_lock lock(mutex_);
    for (;;) {
      ready_.wait(lock, [&] { return stop_ || next_ < parts_.size(); });
      if (stop_) return;
      const auto* name = parts_[next_++];
      ++active_;
      lock.unlock();
      uint64_t bytes = 0;
      std::exception_ptr error;
      try {
        (*part_)(name, bytes);
      } catch (...) {
        error = std::current_exception();
      }
      lock.lock();
      if (error) {
        if (!error_) error_ = error;
        next_ = parts_.size();
      }
      bytes_ += bytes;
      --active_;
      if (!active_ && next_ == parts_.size()) done_.notify_one();
    }
  }

  static constexpr std::array<const char*, 4> parts_{"1", "2", "3", "preview"};
  std::array<std::thread, 2> workers_;
  std::mutex mutex_;
  std::condition_variable ready_, done_;
  const Part* part_ = nullptr;
  size_t next_ = parts_.size(), active_ = 0;
  uint64_t bytes_ = 0;
  std::exception_ptr error_;
  bool stop_ = false;
};

}  // namespace gh::install

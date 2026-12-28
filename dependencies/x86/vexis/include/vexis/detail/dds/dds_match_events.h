#ifndef VEXIS_DETAIL_DDS_DDS_MATCH_EVENTS_H_
#define VEXIS_DETAIL_DDS_DDS_MATCH_EVENTS_H_

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>

#include "vexis/base/timeout.h"

namespace Vexis::detail {

// Discovery and shutdown only. Never hold this lock while querying Fast DDS:
// its listener callbacks may already hold the corresponding endpoint lock.
class DDSMatchEvents {
 public:
  static void Notify() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      ++generation_;
    }
    cv_.notify_all();
  }

  template<typename Matched, typename Stopped>
  static bool Wait(Timeout timeout, Matched matched, Stopped stopped) {
    using Clock = std::chrono::steady_clock;
    const auto now = Clock::now();
    const auto limit = Clock::time_point::max();
    const auto deadline = timeout >= std::chrono::duration_cast<Timeout>(limit - now)
        ? limit : now + timeout;
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
      // Capture before checking, so an event between the check and the wait
      // also wakes us. Other endpoints may have caused the notification.
      const auto before = generation_;
      lock.unlock();
      if (stopped()) return false;
      if (matched()) return true;
      if (Clock::now() >= deadline) return false;
      lock.lock();
      const auto changed = [before] { return generation_ != before; };
      if (deadline == limit) {
        cv_.wait(lock, changed);
      } else if (!cv_.wait_until(lock, deadline, changed)) {
        return false;
      }
    }
  }

 private:
  inline static std::mutex mutex_;
  inline static std::condition_variable cv_;
  inline static uint64_t generation_{0};
};

}  // namespace Vexis::detail

#endif  // VEXIS_DETAIL_DDS_DDS_MATCH_EVENTS_H_

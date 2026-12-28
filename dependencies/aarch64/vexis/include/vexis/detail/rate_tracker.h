#ifndef VEXIS_DETAIL_RATE_TRACKER_H_
#define VEXIS_DETAIL_RATE_TRACKER_H_

#include <atomic>
#include <cstdint>
#include <mutex>

#include "vexis/base/time_types.h"

namespace Vexis {
namespace detail {

class RateTracker {
public:
  explicit RateTracker(Common::Time start = {}) : last_time_(start) {}

  float Read(Common::Time now, std::atomic<uint32_t>& count) {
    std::lock_guard<std::mutex> lock(mutex_);
    const int64_t elapsed_ns = now.ToNsec() - last_time_.ToNsec();
    if (elapsed_ns >= 1000000000LL) {
      const float seconds = static_cast<float>(elapsed_ns) * 1e-9f;
      current_rate_ =
          static_cast<float>(count.exchange(0, std::memory_order_relaxed)) /
          seconds;
      last_time_ = now;
    }
    return current_rate_;
  }

private:
  std::mutex mutex_;
  Common::Time last_time_;
  float current_rate_{0.0f};
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_RATE_TRACKER_H_

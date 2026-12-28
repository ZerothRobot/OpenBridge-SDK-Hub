#ifndef VEXIS_BASE_RATE_H_
#define VEXIS_BASE_RATE_H_

#include <memory>
#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include "vexis/base/timer.h"

struct RateOptions {
  // 0 keeps the normal scheduler. 1-99 requests SCHED_FIFO.
  uint8_t priority{0};
  // -1 keeps the current affinity.
  int cpu_id{-1};
};

class Rate {
public:
  explicit Rate(double hz, const RateOptions& options = {});

  template<class Rep, class Period>
  explicit Rate(std::chrono::duration<Rep, Period> duration,
                const RateOptions& options = {}) {
    const auto count =
        std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    Init(count > 0 ? static_cast<uint64_t>(count) : 0, options);
  }

  ~Rate();

  bool IsActive() const noexcept {
    return active_.load(std::memory_order_acquire);
  }
  bool IsClosed() const noexcept {
    return closed_.load(std::memory_order_acquire);
  }

  [[nodiscard]] bool Resume();
  void Pause();

  // Update the configured rate. An active timer is rearmed; a paused timer
  // remains paused.
  [[nodiscard]] bool SetFrequency(double hz);

  template<class Rep, class Period>
  [[nodiscard]] bool SetPeriod(
      std::chrono::duration<Rep, Period> duration) {
    const auto count =
        std::chrono::duration_cast<std::chrono::nanoseconds>(duration).count();
    if (count <= 0) return false;
    return SetPeriodNsec(static_cast<uint64_t>(count));
  }

  void Close();
  [[nodiscard]] bool WaitNext();
  
  uint64_t CycleMissed() const {
    return last_missed_.load(std::memory_order_relaxed);
  }
  bool SchedulingOk() const noexcept {
    return timer_ && timer_->SchedulingOk();
  }
  std::string LastError() const {
    return timer_ ? timer_->LastError() : "timer is not initialized";
  }

private:
  void Init(uint64_t interval_ns, const RateOptions& options);
  bool SetPeriodNsec(uint64_t interval_ns);

  std::unique_ptr<Timer> timer_;
  mutable std::mutex lifecycle_mutex_;
  std::atomic<uint64_t> interval_ns_{0};
  std::atomic<uint64_t> last_missed_{0};
  std::atomic<bool> active_{false};
  std::atomic<bool> closed_{false};
};


namespace Vexis {
using ::RateOptions;
using ::Rate;
}  // namespace Vexis

#endif  // VEXIS_BASE_RATE_H_

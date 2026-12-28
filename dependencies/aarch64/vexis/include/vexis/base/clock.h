#ifndef VEXIS_BASE_CLOCK_H_
#define VEXIS_BASE_CLOCK_H_

#include "vexis/base/time_types.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>

namespace Common {
class ChannelBase;
}

class Clock {
 public:
  enum class Source {
    kSystem,
    kSteady,
    kTopic,
    kInjected,
  };

  static Clock& Instance();

  Clock(const Clock&) = delete;
  Clock& operator=(const Clock&) = delete;

  Common::Time Now();

  void UseSystemTime();
  void UseSteadyTime();
  [[nodiscard]] bool UseTopicTime(const std::string& topic_name = "/clock");
  void UseInjectedTime();
  [[nodiscard]] bool UpdateInjectedTime(Common::Time time);

  Source GetSource() const noexcept {
    return source_.load(std::memory_order_acquire);
  }
  Common::Time GetExternalTime() const;
  bool IsExternalTimeValid() const;

 private:
  Clock();
  ~Clock();

  void OnClockSample(Common::Time sim_stamp, Common::Time real_stamp);
  void UpdateExternalTime(Common::Time time);
  void CloseTopicSubscription();
  void SetLocalSource(Source source);

  std::atomic<Source> source_{Source::kSystem};
  std::atomic<int64_t> external_offset_nsec_{0};
  std::atomic<bool> external_time_valid_{false};

  std::mutex subscriber_mutex_;
  std::unique_ptr<Common::ChannelBase> clock_subscriber_;
  std::string clock_topic_;
};

namespace Vexis {
using ::Clock;
}  // namespace Vexis

#endif  // VEXIS_BASE_CLOCK_H_

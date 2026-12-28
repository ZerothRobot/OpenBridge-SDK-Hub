#ifndef VEXIS_DETAIL_DEADLINE_SCHEDULER_H_
#define VEXIS_DETAIL_DEADLINE_SCHEDULER_H_

#include <chrono>
#include <cstdint>
#include <functional>
#include <utility>

#include "vexis/detail/timer_scheduler.h"

namespace Vexis {
namespace detail {

using DeadlineId = uint64_t;
constexpr DeadlineId kInvalidDeadlineId = 0;

inline DeadlineId ScheduleDeadline(
    std::chrono::steady_clock::time_point deadline,
    std::function<void()> callback) {
  ScheduledTaskOptions options;
  options.execute_time = deadline;
  options.execution = ScheduledTaskExecution::kTransient;
  options.transient_thread_name = "vexis-act-time";
  return ScheduleTask(std::move(options), std::move(callback));
}

inline void CancelDeadline(DeadlineId id) {
  CancelScheduledTask(id);
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DEADLINE_SCHEDULER_H_

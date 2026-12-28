#ifndef VEXIS_DETAIL_TIMER_SCHEDULER_H_
#define VEXIS_DETAIL_TIMER_SCHEDULER_H_

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>

namespace Vexis {
namespace detail {

using ScheduledTaskId = uint64_t;
using ScheduledTaskGroupId = uint64_t;

constexpr ScheduledTaskId kInvalidScheduledTaskId = 0;
constexpr ScheduledTaskGroupId kInvalidScheduledTaskGroupId = 0;

// The timer thread only detects deadlines and dispatches ready tasks. Callback
// execution always happens on a separate serial worker, the process-wide
// executor, or a tracked transient thread.
enum class ScheduledTaskExecution {
  kSerial,
  kNormal,
  kRealTime,
  kTransient
};

struct ScheduledTaskOptions {
  std::chrono::steady_clock::time_point execute_time;
  std::chrono::steady_clock::time_point expire_time{
      std::chrono::steady_clock::time_point::max()};
  std::chrono::nanoseconds interval{0};
  int priority{0};
  ScheduledTaskGroupId group_id{kInvalidScheduledTaskGroupId};
  ScheduledTaskExecution execution{ScheduledTaskExecution::kSerial};
  std::string transient_thread_name{"vexis-timer-task"};
};

ScheduledTaskGroupId CreateScheduledTaskGroup();

ScheduledTaskId ScheduleTask(
    ScheduledTaskOptions options,
    std::function<void()> callback);

void CancelScheduledTask(ScheduledTaskId id);
void CancelScheduledTaskGroup(ScheduledTaskGroupId group_id);

// Release callback executors owned by the timer subsystem and stop the timer
// detector when no non-TimerEvent deadlines remain. The detector is
// restartable, so a later internal Action deadline can start it again.
void ReleaseScheduledTaskResources();

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_TIMER_SCHEDULER_H_

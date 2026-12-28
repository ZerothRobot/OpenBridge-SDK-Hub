#ifndef VEXIS_BASE_TIMER_H_
#define VEXIS_BASE_TIMER_H_

#include <atomic>
#include <cstdint>
#include <string>
#include <sys/types.h>

class Timer {
public:
  // priority: 1-99 (SCHED_FIFO), 0 (SCHED_OTHER)
  // cpu_id: -1 (不绑定), >=0 (绑定核心)
  Timer(uint64_t interval_ns, uint8_t priority = 0, int cpu_id = -1);
  ~Timer();

  // 重新设置周期并启动 (若 interval_ns 为 0 则会停止)
  // 如果当前处于阻塞状态，调用此函数会唤醒
  bool TimerReset(uint64_t interval_ns);

  // 停止计时，并唤醒正在等待的 WaitForTimerInterrupt()。
  void TimerStop();

  // 关闭句柄。此时 WaitForTimerInterrupt 会立即返回 0。
  void TimerClose();

  // 阻塞等待。
  // 返回 > 0: 错过的周期数 (expirations)
  // 返回 0: Timer 被关闭 (Close) 或出错
  uint64_t WaitForTimerInterrupt();

  bool TimerEnabled() const { return enabled_.load(std::memory_order_acquire); }
  bool SchedulingOk() const noexcept { return scheduling_ok_; }
  const std::string& LastError() const noexcept { return last_error_; }

private:
  int fd_;
  int wake_fd_;
  uint64_t interval_ns_;
  uint8_t priority_;
  int cpu_id_;
  bool scheduling_applied_{false};
  bool scheduling_ok_{true};
  std::string last_error_;
  std::atomic<bool> enabled_{false};
  std::atomic<bool> closed_{false};

  void DisarmAndWake();
  void ApplyThreadScheduling();
  bool SetThreadPriority(uint8_t priority);
  bool SetCpuAffinity(int cpu_id);
};


namespace Vexis {
using ::Timer;
}  // namespace Vexis

#endif

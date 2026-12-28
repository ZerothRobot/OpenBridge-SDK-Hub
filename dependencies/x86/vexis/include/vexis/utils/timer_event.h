#ifndef VEXIS_UTILS_TIMER_EVENT_H_
#define VEXIS_UTILS_TIMER_EVENT_H_

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <tuple>
#include <unordered_set>
#include <utility>
#include "vexis/base/time_types.h"

namespace Vexis {

// 定时事件类。多个实例共享进程级定时调度器。
//
// 线程模型说明：
//   定时线程      — 只通过 timerfd/epoll 检测到期任务，不执行 callback。
//   kSingleThread — callback 在独立的全局串行执行线程运行。
//                   耗时 callback 会阻塞后续串行 callback，但不阻塞计时。
//   kThreadPool   — 到期任务提交到进程级 PthreadPool，callback 可并发执行。
//                   用户需自行处理 callback 间的数据竟态。
//
// 生命周期说明：
//   callback 内捕获的数据必须保证其生命周期不短于 TimerEvent 对象。
//   析构会取消尚未开始的 callback；已经开始运行的 callback 不会被强制终止。
class TimerEvent {
 public:
  enum class Mode {
    kSingleThread,
    kThreadPool
  };

  enum class Priority {
    kLow      = 0,
    kNormal   = 1,
    kHigh     = 2,
    kRealTime = 3
  };

  enum class TriggerMode {
    // 立即推入一次性任务，周期调度不受影响（队列可同时存在两个本事件的任务）
    kFire,
    // 立即触发并将周期起点重置为 now()，取消原有的下一次周期任务
    kAdvance
  };

  // 必须在第一个 TimerEvent 调度或 Trigger() 之前调用
  // 若不调用则默认使用 kSingleThread 模式
  static void SetMode(Mode mode, int pool_threads = 4);

  // 停止全部 TimerEvent 任务。调用后所有 Schedule*()/Trigger() 均无效；
  // 共享定时内核仍可继续服务 Action 等内部 deadline。
  static void Shutdown();

  // 构造函数只绑定回调，不会自动加入调度。
  template<typename Func, typename... Args>
  TimerEvent(Priority priority, Func&& func, Args&&... args);

  ~TimerEvent();

  // 设置周期任务。若当前实例已有任务，会取消旧调度并从现在重新计时。
  // 参数非法时返回 false 且旧调度保持不变；全局已经 Shutdown() 时返回 false。
  [[nodiscard]] bool SchedulePeriodic(double hz);
  [[nodiscard]] bool SchedulePeriodic(std::chrono::nanoseconds period);

  // 从现在起延迟一段时间后单次执行。delay = 0 表示尽快执行。
  [[nodiscard]] bool ScheduleAfter(std::chrono::nanoseconds delay);

  // 按墙上绝对时间单次执行。已经晚于 fire_at + max_late 时返回 false，
  // 不会替换当前实例已有的有效调度。
  [[nodiscard]] bool ScheduleAt(
      std::chrono::system_clock::time_point fire_at,
      std::chrono::nanoseconds max_late);
  [[nodiscard]] bool ScheduleAt(Common::Time fire_at, Common::Time max_late);

  // 取消当前所有待执行任务；之后仍可再次 Schedule*()/Trigger()。
  // 已经进入用户回调的任务会自然执行完毕。
  void Cancel();

  // 手动触发一次
  void Trigger(TriggerMode mode = TriggerMode::kFire);

  TimerEvent(const TimerEvent&) = delete;
  TimerEvent& operator=(const TimerEvent&) = delete;

 private:
  // ── 内部任务描述 ─────────────────────────────────────────────────
  struct Task {
    std::chrono::steady_clock::time_point execute_time;
    std::chrono::steady_clock::time_point expire_time;
    int      priority;
    uint64_t expected_gen;
    std::shared_ptr<std::atomic<uint64_t>> gen_ref;
    uint64_t interval_ns;   // 0 = 单次任务，> 0 = 周期任务
    std::function<void()> callback;
  };

  // ── 全局静态调度器 ───────────────────────────────────────────────
  struct Scheduler {
    std::mutex              mtx;
    std::unordered_set<uint64_t> groups;
    std::atomic<size_t>      active_callbacks{0};
    std::mutex               active_mtx;
    std::condition_variable  active_cv;
    Mode                    mode   {Mode::kSingleThread};
    int                     pool_n {4};
    std::atomic<bool>       shut_down{false};  // Shutdown() 后禁止重启
    bool                    started{false};

    ~Scheduler();
    uint64_t RegisterEvent();
    void UnregisterEvent(uint64_t group_id);
    bool Push(uint64_t group_id, Task task);
    void RequestShutdown();
    void WaitForCallbacks();
  };

  static Scheduler& GetScheduler();

  // 构造并推入一个 Task
  bool PushTask(
      std::chrono::steady_clock::time_point fire_at,
      uint64_t interval_ns,
      std::chrono::steady_clock::time_point expire_time =
          std::chrono::steady_clock::time_point::max());
  void CancelLocked();

  static std::chrono::steady_clock::time_point ToSteadyTime(
      std::chrono::system_clock::time_point system_time);
  static std::chrono::nanoseconds ToNanoseconds(Common::Time time);
  static uint64_t HzToIntervalNs(double hz);

  template<typename Func, typename... Args>
  void SetCallback(Func&& func, Args&&... args);

  int                                    priority_;
  std::atomic<uint64_t>                  interval_ns_;
  std::function<void()>                  callback_;
  std::shared_ptr<std::atomic<uint64_t>> gen_;  // 懒删除世代计数器
  uint64_t                               task_group_id_;
  std::mutex                             control_mutex_;
};

// ── 模板构造函数（定义须在头文件）────────────────────────────────────
template<typename Func, typename... Args>
TimerEvent::TimerEvent(Priority priority, Func&& func, Args&&... args)
    : priority_(static_cast<int>(priority)),
      interval_ns_(0),
      gen_(std::make_shared<std::atomic<uint64_t>>(0)),
      task_group_id_(GetScheduler().RegisterEvent()) {
  SetCallback(std::forward<Func>(func), std::forward<Args>(args)...);
}

template<typename Func, typename... Args>
void TimerEvent::SetCallback(Func&& func, Args&&... args) {
  callback_ = [f   = std::forward<Func>(func),
               tup = std::make_tuple(std::forward<Args>(args)...)]() mutable {
    // Timer callbacks are reusable. Moving the callable/arguments here would
    // leave periodic callbacks in a moved-from state after their first tick.
    std::apply(f, tup);
  };
}

} // namespace Vexis

#endif  // VEXIS_UTILS_TIMER_EVENT_H_

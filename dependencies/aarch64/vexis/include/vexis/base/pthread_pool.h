#ifndef PTHREAD_POOL_H_
#define PTHREAD_POOL_H_

#include "vexis/base/task_qos.h"

#include <pthread.h>
#include <sched.h>
#include <functional>
#include <utility>
#include <memory>
#include <tuple>
#include <vector>
#include <unordered_map>
#include <cstdint>
#include <atomic>
#include <mutex>

namespace Vexis {

struct PoolConfig {
  int min_threads;
  int max_threads;
  int8_t qos_param;           // 任务调度参数，对应 TaskQoS
  std::vector<int> cpu_cores; // 要绑定的 CPU 核心编号 (例如 {2, 3})
  size_t max_pending_tasks{256}; // 满时由调用方同步执行，形成背压
};

// =======================================================
// InnerPool: 底层物理线程池执行引擎
// =======================================================
class InnerPool {
 public:
  InnerPool(const PoolConfig& config);
  ~InnerPool();

  template <typename Func, typename... Args>
  bool AddTask(Func&& func, Args&&... args) {
    if constexpr (sizeof...(Args) == 0) {
      return Enqueue(std::forward<Func>(func));
    } else {
      // 用 lambda + std::apply 替代 std::bind，避免其引用语义歧义并更易被编译器内联
      auto task = [f = std::forward<Func>(func),
                   tup = std::make_tuple(std::forward<Args>(args)...)]() mutable {
        std::apply(std::move(f), std::move(tup));
      };
      return Enqueue(std::move(task));
    }
  }

  // 状态统计使用原子读取，不占用任务队列锁。
  int GetBusyNum() const { return busy_pthread_num_.load(std::memory_order_relaxed); }
  int GetLiveNum() const { return live_pthread_num_.load(std::memory_order_relaxed); }
  int GetTaskNum();
  bool Enqueue(std::function<void()> task);

 private:
  static void *ManagerPool(void *arg);
  static void *WorkPool(void *arg);

 private:
  static constexpr int kAddNumber = 2;
  PoolConfig config_;

  // 预分配定长环形任务队列，消除 std::deque 块分配开销
  std::vector<std::function<void()>> task_ring_;
  size_t ring_head_{0};
  size_t ring_tail_{0};
  size_t task_count_{0};
  pthread_t *workers_{nullptr};
  pthread_t manager_{};
  
  // 高频状态使用原子变量，任务队列和缩容计数由 lock_ 保护。
  std::atomic<bool> is_shut_down_; 
  std::atomic<int> live_pthread_num_;        
  alignas(64) std::atomic<int> busy_pthread_num_;        
  
  int max_pthread_num_;         
  int min_pthread_num_;         
  int exit_pthread_num_; // 缩容信号（由 lock_ 保护即可）
  int idle_workers_{0};  // 空闲等待中的 worker 数（由 lock_ 保护）

  pthread_mutex_t lock_;        
  pthread_cond_t queue_not_empty_cond_; 
  pthread_cond_t manager_cond_;
  bool lock_initialized_{false};
  bool queue_cond_initialized_{false};
  bool manager_cond_initialized_{false};
  bool manager_started_{false};
  std::atomic<bool> usable_{false};
};

// =======================================================
// PthreadPool: 多策略线程池大管家 (动态路由门面)
// =======================================================
class PthreadPool {
 public:
  PthreadPool() = default; 
  ~PthreadPool();

  void EnableQoS(TaskQoS qos, const PoolConfig& config);
  void PrintPoolStatus();
  static bool IsCurrentThreadWorker();
  uint64_t RejectedTaskCount() const noexcept {
    return rejected_tasks_.load(std::memory_order_relaxed);
  }

  template <typename Func, typename... Args>
  bool AddTask(TaskQoS qos, Func&& func, Args&&... args) {
    if constexpr (sizeof...(Args) == 0) {
      return AddTaskFunction(qos, std::forward<Func>(func));
    } else {
      auto task = [f = std::forward<Func>(func),
                   tup = std::make_tuple(std::forward<Args>(args)...)]() mutable {
        std::apply(std::move(f), std::move(tup));
      };
      return AddTaskFunction(qos, std::move(task));
    }
  }

  // Non-template ABI boundary. Public headers never access PthreadPool's
  // member layout when submitting tasks, which keeps applications safe when
  // the internal routing implementation changes between SDK builds.
  bool AddTaskFunction(TaskQoS qos, std::function<void()> task);

 private:
  static constexpr size_t QoSSlotIndex(TaskQoS qos) noexcept {
    return qos == TaskQoS::kRealTime ? 0 : (qos == TaskQoS::kNormal ? 1 : 2);
  }

  std::mutex pools_mutex_;
  std::unordered_map<TaskQoS, PoolConfig> configs_;
  std::unordered_map<TaskQoS, std::unique_ptr<InnerPool>> pools_;
  std::atomic<InnerPool*> fast_pools_[2]{nullptr, nullptr};
  std::atomic<uint64_t> rejected_tasks_{0};
};

} // namespace Vexis

#endif // PTHREAD_POOL_H_

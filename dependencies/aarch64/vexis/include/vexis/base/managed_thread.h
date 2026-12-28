#ifndef VEXIS_BASE_MANAGED_THREAD_H_
#define VEXIS_BASE_MANAGED_THREAD_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

namespace Vexis {

class PthreadPool;
struct ManagedThreadControl;

// Move-only RAII handle for a Vexis-owned service thread. Stop requests,
// wake-ups and joins all pass through this common implementation instead of
// being reimplemented by each utility.
class ManagedThread {
 public:
  ManagedThread() = default;
  ~ManagedThread();

  ManagedThread(const ManagedThread&) = delete;
  ManagedThread& operator=(const ManagedThread&) = delete;
  ManagedThread(ManagedThread&& other) noexcept;
  ManagedThread& operator=(ManagedThread&& other) noexcept;

  bool Joinable() const;
  std::thread::id GetId() const;
  void RequestStop();
  void Join();
  void StopAndJoin();

 private:
  explicit ManagedThread(std::shared_ptr<ManagedThreadControl> control);
  std::shared_ptr<ManagedThreadControl> control_;
  friend class ThreadRuntime;
};

struct ManagedThreadInfo {
  uint64_t id{0};
  std::string name;
  bool running{false};
  bool stop_requested{false};
  bool finished{false};
};

struct ThreadRuntimeStats {
  size_t executor_users{0};
  size_t dedicated_threads{0};
  uint64_t rejected_tasks{0};
};

// Process-wide thread governance:
//   * short callback tasks share one QoS-aware PthreadPool;
//   * long-running/blocking loops use ManagedThread;
//   * every Vexis-owned thread is named, registered and released through this
//     runtime, independently of communication enable_pool settings.
class ThreadRuntime {
 public:
  static PthreadPool* AcquireExecutor();
  static void ReleaseExecutor();
  static PthreadPool* Executor();
  static ThreadRuntimeStats Stats();
  static std::vector<ManagedThreadInfo> SnapshotManagedThreads();
  static void ShutdownAllManagedThreads();

  // Set process-wide DDS and LCM receiver scheduling before starting them.
  // While receivers are active, only an identical request is accepted.
  // CPU -1 inherits affinity, 0..63 selects a CPU. Priority 0 selects
  // SCHED_OTHER, 1..99 requests SCHED_FIFO (subject to OS permissions).
  static bool ConfigureReceiveThread(int cpu, int priority = 50);

  // Configure the shared serial dispatcher, including a running one.
  // cpu = -1 restores inherited affinity. Priority 0 selects SCHED_OTHER,
  // 1..99 requests SCHED_FIFO. Returns whether the request was accepted.
  static bool ConfigureCallbackThread(int cpu, int priority = 50);

  // Configure the process-wide normal callback executor before its first
  // AcquireExecutor(). Returns false once any component has created it.
  static bool ConfigureNormalExecutorThreads(size_t threads);

  template<typename Func, typename... Args>
  static ManagedThread CreateDedicatedThread(
      std::string name, Func&& func, Args&&... args) {
    return StartManagedThreadFunction(
        std::move(name), {},
        MakeTask(std::forward<Func>(func), std::forward<Args>(args)...),
        false);
  }

  template<typename StopFunc, typename Func, typename... Args>
  static ManagedThread StartManagedThread(
      std::string name, StopFunc&& stop_func,
      Func&& func, Args&&... args) {
    return StartManagedThreadFunction(
        std::move(name),
        std::function<void()>(std::forward<StopFunc>(stop_func)),
        MakeTask(std::forward<Func>(func), std::forward<Args>(args)...),
        false);
  }

  // Transient threads are still registered and exception-protected. They
  // release their native handle at completion because no component owns a
  // ManagedThread handle (used by action waiters and self-stop finalizers).
  template<typename Func, typename... Args>
  static void StartTrackedDetachedThread(
      std::string name, Func&& func, Args&&... args) {
    StartManagedThreadFunction(
        std::move(name), {},
        MakeTask(std::forward<Func>(func), std::forward<Args>(args)...),
        true);
  }

  template<typename StopFunc, typename Func, typename... Args>
  static void StartManagedTransientThread(
      std::string name, StopFunc&& stop_func,
      Func&& func, Args&&... args) {
    StartManagedThreadFunction(
        std::move(name),
        std::function<void()>(std::forward<StopFunc>(stop_func)),
        MakeTask(std::forward<Func>(func), std::forward<Args>(args)...),
        true);
  }

 private:
  template<typename Func, typename... Args>
  static std::function<void()> MakeTask(Func&& func, Args&&... args) {
    auto task = [fn = std::forward<Func>(func),
                 params = std::make_tuple(std::forward<Args>(args)...)]() mutable {
      std::apply(std::move(fn), std::move(params));
    };
    // std::function requires a copyable target. The shared holder also lets
    // callers submit move-only lambdas, such as executor teardown tasks.
    auto holder = std::make_shared<decltype(task)>(std::move(task));
    return [holder]() mutable { (*holder)(); };
  }

  static ManagedThread StartManagedThreadFunction(
      std::string name, std::function<void()> stop_callback,
      std::function<void()> task, bool auto_release);
  static void SetCurrentThreadName(const std::string& name);
  static void UnregisterManagedThread(uint64_t id);
  friend class ManagedThread;
};

}  // namespace Vexis

#endif  // VEXIS_BASE_MANAGED_THREAD_H_

#ifndef VEXIS_DETAIL_SERIAL_CALLBACK_RUNTIME_H_
#define VEXIS_DETAIL_SERIAL_CALLBACK_RUNTIME_H_

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>

namespace Vexis {
namespace detail {

class SerialCallbackEndpoint {
 public:
  virtual ~SerialCallbackEndpoint() = default;

  // Return true when more work is already pending and the endpoint should be
  // scheduled again without waiting for another transport notification.
  virtual bool DispatchAvailable() = 0;
};

struct SerialCallbackWaitTarget {
  const std::atomic<uint32_t>* counter{nullptr};
  uint32_t expected{0};
  bool pending{false};
};

class SerialCallbackWaitEndpoint : public SerialCallbackEndpoint {
 public:
  virtual SerialCallbackWaitTarget BeginWait() = 0;
  virtual void EndWait() = 0;
  virtual void WakeWait() = 0;
  virtual bool HasPendingWork() const noexcept { return false; }
  virtual uint32_t AdaptiveSpinIterations() const noexcept { return 0; }
};

// Process-wide callback dispatcher. Transport callbacks only Schedule() an
// endpoint, while SHM notification futexes are waited here directly. Thus the
// default path executes all communication callbacks on one managed thread
// without an extra SHM hand-off.
class SerialCallbackRuntime {
 public:
  struct Registration;
  using Handle = std::shared_ptr<Registration>;

  static Handle Register(SerialCallbackEndpoint* endpoint);
  static Handle RegisterWait(SerialCallbackWaitEndpoint* endpoint);
  static bool Schedule(const Handle& handle) noexcept;
  static void Unregister(Handle* handle) noexcept;

  // Keeps the dispatcher alive for clients which only use Post(), such as a
  // request callback that transfers ownership before leaving a dependency
  // thread.
  static void Acquire();
  static void Release() noexcept;

  static bool IsDispatcherThread() noexcept;
  static bool IsCurrent(const Handle& handle) noexcept;

  // Enqueue an owned callback without blocking the caller. Intended for
  // dependency callbacks that can transfer request/sample ownership.
  static bool Post(std::function<void()> callback) noexcept;
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_SERIAL_CALLBACK_RUNTIME_H_

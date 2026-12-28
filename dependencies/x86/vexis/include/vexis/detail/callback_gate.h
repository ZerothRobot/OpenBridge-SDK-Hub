#ifndef VEXIS_DETAIL_CALLBACK_GATE_H_
#define VEXIS_DETAIL_CALLBACK_GATE_H_

#include <atomic>
#include <cstdint>
#include <memory>
#include <utility>

namespace Vexis {
namespace detail {

// A callback ticket binds an accepted message/request to one enabled
// generation. Toggling the gate invalidates already queued tickets, including
// across a fast disable/enable cycle.
class CallbackGate {
 private:
  struct State {
    // Isolate the read-mostly generation word from std::make_shared's control
    // block refcounts so pooled SharedTicket copies do not cause false sharing.
    alignas(64) std::atomic<uint64_t> value{1};
  };

 public:
  using Ticket = uint64_t;

  class SharedTicket {
   public:
    bool Allows() const noexcept {
      return (ticket_ & 1U) != 0 && state_ &&
             state_->value.load(std::memory_order_acquire) == ticket_;
    }

   private:
    SharedTicket(std::shared_ptr<const State> state, Ticket ticket)
        : state_(std::move(state)), ticket_(ticket) {}

    std::shared_ptr<const State> state_;
    Ticket ticket_{0};
    friend class CallbackGate;
  };

  CallbackGate() : state_(std::make_shared<State>()) {}

  bool SetEnabled(bool enabled) noexcept {
    uint64_t current = state_->value.load(std::memory_order_acquire);
    while (static_cast<bool>(current & 1U) != enabled) {
      const uint64_t next =
          (((current >> 1U) + 1U) << 1U) | static_cast<uint64_t>(enabled);
      if (state_->value.compare_exchange_weak(
              current, next,
              std::memory_order_acq_rel,
              std::memory_order_acquire)) {
        return true;
      }
    }
    return true;
  }

  bool IsEnabled() const noexcept {
    return (state_->value.load(std::memory_order_acquire) & 1U) != 0;
  }

  Ticket Capture() const noexcept {
    return state_->value.load(std::memory_order_acquire);
  }

  bool Allows(Ticket ticket) const noexcept {
    return (ticket & 1U) != 0 &&
           state_->value.load(std::memory_order_acquire) == ticket;
  }

  SharedTicket Share(Ticket ticket) const noexcept {
    return SharedTicket(state_, ticket);
  }

 private:
  std::shared_ptr<State> state_;
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_CALLBACK_GATE_H_

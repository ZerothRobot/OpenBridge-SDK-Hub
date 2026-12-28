#ifndef VEXIS_DETAIL_CHANNEL_ENDPOINT_HPP_
#define VEXIS_DETAIL_CHANNEL_ENDPOINT_HPP_

#include <cstddef>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <string>
#include <typeindex>
#include <utility>

#include "vexis/base/channel_base.h"
#include "vexis/base/managed_thread.h"
#include "vexis/detail/type_name.hpp"

namespace Vexis {
namespace detail {

struct BackendAccessState {
  // Bit 0 closes acquisition; remaining bits hold active readers in units of
  // two. One atomic word makes Close() and acquisition linearizable without
  // placing a mutex on the Channel hot path.
  alignas(64) std::atomic_uint64_t access{0};
  alignas(64) std::mutex mutex;
  std::condition_variable cv;
};

inline thread_local const Common::EndpointBase*
    g_active_backend_endpoint{nullptr};

template<typename Backend, typename = void>
struct HasCurrentCallbackQuery : std::false_type {};

template<typename Backend>
struct HasCurrentCallbackQuery<
    Backend,
    std::void_t<decltype(
        std::declval<const Backend&>().IsCurrentCallbackThread())>>
    : std::true_type {};

template<typename Backend>
bool IsCurrentBackendCallback(const Backend& backend) noexcept {
  if constexpr (HasCurrentCallbackQuery<Backend>::value) {
    return backend.IsCurrentCallbackThread();
  }
  return false;
}

template<typename Backend>
void RetireBackend(
    std::unique_ptr<Backend> backend,
    std::shared_ptr<BackendAccessState> access_state = {}) noexcept {
  if (!backend) return;
  try {
    ThreadRuntime::StartTrackedDetachedThread(
        "vexis-close", [backend = std::move(backend),
                         access_state = std::move(access_state)]() mutable {
          if (access_state) {
            std::unique_lock<std::mutex> lock(access_state->mutex);
            access_state->cv.wait(lock, [&access_state] {
              return (access_state->access.load(std::memory_order_acquire) &
                      ~uint64_t{1}) == 0;
            });
          }
          backend.reset();
        });
  } catch (...) {
    // Resource exhaustion must not turn a callback-side Close() into a
    // deadlock or use-after-free. Leaking only this already-closed endpoint is
    // the safest last resort during process teardown.
    (void)backend.release();
  }
}

template<typename Backend,
         typename Message,
         typename Base,
         Common::ChannelTransport Transport,
         Common::ChannelRole Role>
class ChannelEndpoint : public Base {
 public:
  using Type = Message;

  class BackendAccess {
   public:
    BackendAccess() = default;
    ~BackendAccess() { Reset(); }
    BackendAccess(const BackendAccess&) = delete;
    BackendAccess& operator=(const BackendAccess&) = delete;
    BackendAccess(BackendAccess&& other) noexcept
        : state_(std::exchange(other.state_, nullptr)),
          backend_(std::exchange(other.backend_, nullptr)),
          owner_(std::exchange(other.owner_, nullptr)),
          previous_active_(other.previous_active_) {
      other.previous_active_ = nullptr;
    }
    BackendAccess& operator=(BackendAccess&& other) noexcept {
      if (this != &other) {
        Reset();
        state_ = std::exchange(other.state_, nullptr);
        backend_ = std::exchange(other.backend_, nullptr);
        owner_ = std::exchange(other.owner_, nullptr);
        previous_active_ = other.previous_active_;
        other.previous_active_ = nullptr;
      }
      return *this;
    }
    explicit operator bool() const noexcept { return backend_ != nullptr; }
    Backend* operator->() const noexcept { return backend_; }
    Backend* Get() const noexcept { return backend_; }

   private:
    BackendAccess(BackendAccessState* state,
                  Backend* backend,
                  const ChannelEndpoint* owner)
        : state_(state),
          backend_(backend),
          owner_(owner) {
      if constexpr (Role != Common::ChannelRole::kPublisher) {
        previous_active_ = g_active_backend_endpoint;
        g_active_backend_endpoint = owner;
      }
    }
    void Reset() noexcept {
      if (state_) ReleaseBackendAccess(state_);
      if constexpr (Role != Common::ChannelRole::kPublisher) {
        if (owner_ && g_active_backend_endpoint == owner_) {
          g_active_backend_endpoint = previous_active_;
        }
      }
      state_ = nullptr;
      backend_ = nullptr;
      owner_ = nullptr;
      previous_active_ = nullptr;
    }
    BackendAccessState* state_{nullptr};
    Backend* backend_{nullptr};
    const ChannelEndpoint* owner_{nullptr};
    const Common::EndpointBase* previous_active_{nullptr};
    friend class ChannelEndpoint;
  };

  ~ChannelEndpoint() override { Close(); }

  std::string GetTopicName() const override { return topic_name_; }
  std::string GetTypeName() const override {
    if constexpr (Transport == Common::ChannelTransport::kDDS) {
      auto backend = AcquireBackend();
      return backend ? backend->GetTypeName() : std::string{};
    }
    return CachedTypeName<Message>();
  }
  float GetRate() override {
    auto backend = AcquireBackend();
    return backend ? backend->GetRate() : 0.0f;
  }
  int GetMatchedCount() override {
    auto backend = AcquireBackend();
    return backend ? backend->GetMatchedCount() : 0;
  }
  Common::Time GetPublishTime() override {
    auto backend = AcquireBackend();
    return backend ? backend->GetPublishTime() : Common::Time{};
  }
  bool Ok() const noexcept override {
    auto backend = AcquireBackend();
    return backend && backend->Ok();
  }
  std::string LastError() const override {
    if (!last_error_.empty()) return last_error_;
    return Ok() ? std::string{}
                : std::string(EndpointName()) + " is closed";
  }
  Common::ChannelTransport GetTransport() const noexcept override {
    return Transport;
  }
  Common::ChannelRole GetRole() const noexcept override { return Role; }
  std::type_index GetMessageType() const noexcept override {
    return typeid(Message);
  }
  int32_t GetScope() const noexcept override { return scope_; }
  int32_t GetMode() const noexcept override {
    return style_ & 0x0000FF00;
  }
  void Close() override {
    std::call_once(close_once_, [this] {
      this->BeginClose();
      const uint64_t previous =
          backend_access_state_->access.fetch_or(1, std::memory_order_acq_rel);
      auto backend = std::move(backend_);
      bool current_access = false;
      if constexpr (Role != Common::ChannelRole::kPublisher) {
        current_access = g_active_backend_endpoint == this;
      }
      if (backend &&
          (current_access || IsCurrentBackendCallback(*backend))) {
        RetireBackend(std::move(backend), backend_access_state_);
      } else {
        if ((previous & ~uint64_t{1}) != 0) {
          std::unique_lock<std::mutex> lock(backend_access_state_->mutex);
          backend_access_state_->cv.wait(lock, [this] {
            return (backend_access_state_->access.load(
                        std::memory_order_acquire) & ~uint64_t{1}) == 0;
          });
        }
        raw_backend_ = nullptr;
        backend.reset();
      }
    });
  }

 protected:
  ChannelEndpoint(std::unique_ptr<Backend> backend,
                  std::string topic_name,
                  int32_t style,
                  int32_t scope,
                  const std::string& source_topic)
      : backend_(std::move(backend)),
        raw_backend_(backend_.get()),
        topic_name_(std::move(topic_name)),
        style_(style),
        scope_(scope) {
    if (!backend_ || !backend_->Ok()) {
      last_error_ = std::string(EndpointName()) +
                    " creation failed for topic '" + source_topic + "'";
    }
  }

  bool IsClosing() const noexcept {
    return (backend_access_state_->access.load(std::memory_order_acquire) &
            uint64_t{1}) != 0;
  }

  BackendAccess AcquireBackend() const noexcept {
    auto* state = backend_access_state_.get();
    const uint64_t previous =
        state->access.fetch_add(2, std::memory_order_acquire);
    if ((previous & uint64_t{1}) != 0) {
      ReleaseBackendAccess(state);
      return {};
    }
    return BackendAccess(state, raw_backend_, this);
  }

 private:
  static const char* EndpointName() noexcept {
    if constexpr (Transport == Common::ChannelTransport::kDDS) {
      return Role == Common::ChannelRole::kPublisher
                 ? "DDS publisher"
                 : "DDS subscriber";
    } else if constexpr (
        Transport == Common::ChannelTransport::kZenoh) {
      return Role == Common::ChannelRole::kPublisher
                 ? "Zenoh publisher"
                 : "Zenoh subscriber";
    } else if constexpr (
        Transport == Common::ChannelTransport::kShm) {
      return Role == Common::ChannelRole::kPublisher
                 ? "SHM publisher"
                 : "SHM subscriber";
    }
    if constexpr (Transport == Common::ChannelTransport::kLCM) {
      return Role == Common::ChannelRole::kPublisher
                 ? "LCM publisher" : "LCM subscriber";
    }
    return "channel";
  }

  std::unique_ptr<Backend> backend_;
  Backend* raw_backend_{nullptr};
  std::shared_ptr<BackendAccessState> backend_access_state_{
      std::make_shared<BackendAccessState>()};
  std::string topic_name_;
  int32_t style_{0};
  int32_t scope_{-1};
  std::string last_error_;
  std::once_flag close_once_;

  static void ReleaseBackendAccess(BackendAccessState* state) noexcept {
    const uint64_t previous =
        state->access.fetch_sub(2, std::memory_order_release);
    // Only the last access after Close() needs to wake a waiter.
    if (previous == 3) {
      std::lock_guard<std::mutex> lock(state->mutex);
      state->cv.notify_all();
    }
  }
};

template<typename Backend,
         typename Message,
         Common::ChannelTransport Transport>
class SubscriberChannelEndpoint
    : public ChannelEndpoint<
          Backend,
          Message,
          Common::SubscriberChannelBase,
          Transport,
          Common::ChannelRole::kSubscriber> {
  using Base =
      ChannelEndpoint<Backend,
                      Message,
                      Common::SubscriberChannelBase,
                      Transport,
                      Common::ChannelRole::kSubscriber>;

 public:
  using Type = Message;
  using Callback = std::function<void(const Message&)>;

  bool IsUpdate(uint16_t msec) override {
    auto backend = this->AcquireBackend();
    return backend && backend->IsUpdate(msec);
  }
  bool SetCallbackEnabled(bool enabled) override {
    auto backend = this->AcquireBackend();
    return backend && backend->SetCallbackEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept override {
    auto backend = this->AcquireBackend();
    return backend && backend->IsCallbackEnabled();
  }
  bool EnableCache(int capacity) override {
    auto backend = this->AcquireBackend();
    if (!backend || capacity <= 0) return false;
    backend->EnableCache(capacity);
    return true;
  }
  bool ClearCache() override {
    auto backend = this->AcquireBackend();
    if (!backend) return false;
    backend->ClearCache();
    return true;
  }
  std::deque<std::shared_ptr<Message>> GetCache(std::size_t num = 0) {
    auto backend = this->AcquireBackend();
    return backend ? backend->GetCache(num)
                   : std::deque<std::shared_ptr<Message>>{};
  }
  std::deque<std::shared_ptr<void>> GetCacheVoid(
      std::size_t num = 0) override {
    std::deque<std::shared_ptr<void>> result;
    for (auto& message : GetCache(num)) {
      result.push_back(std::move(message));
    }
    return result;
  }

 protected:
  using Base::Base;
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_CHANNEL_ENDPOINT_HPP_

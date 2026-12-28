#ifndef VEXIS_BASE_CHANNEL_BASE_H_
#define VEXIS_BASE_CHANNEL_BASE_H_

#include "vexis/base/channel_types.h"
#include "vexis/base/time_types.h"

#include <cstddef>
#include <deque>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <typeindex>
#include <utility>

namespace Common {
class EndpointBase {
  public:
    virtual ~EndpointBase() = default;
    virtual void Close() = 0;
};

class CallbackEndpointBase : public EndpointBase {
  public:
    ~CallbackEndpointBase() override = default;
    virtual bool SetCallbackEnabled(bool enabled) = 0;
    virtual bool IsCallbackEnabled() const noexcept = 0;
};

class ChannelBase : public EndpointBase {
  private:
    struct LifecycleState {
      mutable std::shared_mutex mutex;
      bool open{true};
    };

  public:
    class AccessToken;

    class AccessGuard {
     public:
      AccessGuard() = default;
      explicit operator bool() const noexcept { return active_; }

     private:
      AccessGuard(std::shared_ptr<LifecycleState> state,
                  std::shared_lock<std::shared_mutex> lock,
                  bool active)
          : state_(std::move(state)),
            lock_(std::move(lock)),
            active_(active) {}
      std::shared_ptr<LifecycleState> state_;
      std::shared_lock<std::shared_mutex> lock_;
      bool active_{false};
      friend class AccessToken;
      friend class ChannelBase;
    };

    class AccessToken {
     public:
      AccessToken() = default;

      AccessGuard Acquire() const {
        auto state = state_.lock();
        if (!state) return {};
        std::shared_lock<std::shared_mutex> lock(state->mutex);
        return AccessGuard(state, std::move(lock), state->open);
      }

     private:
      explicit AccessToken(std::weak_ptr<LifecycleState> state)
          : state_(std::move(state)) {}
      std::weak_ptr<LifecycleState> state_;
      friend class ChannelBase;
    };

    ~ChannelBase() override { BeginClose(); }
    virtual std::string GetTopicName() const = 0;
    virtual std::string GetTypeName() const = 0;
    virtual float GetRate() = 0;
    virtual int GetMatchedCount() = 0;
    virtual Common::Time GetPublishTime() = 0;
    virtual bool Ok() const noexcept { return true; }
    virtual std::string LastError() const { return {}; }

    // Defaults let generic monitoring accept custom ChannelBase
    // implementations that do not expose transport metadata.
    virtual ChannelTransport GetTransport() const noexcept {
      return ChannelTransport::kUnknown;
    }
    virtual ChannelRole GetRole() const noexcept {
      return ChannelRole::kUnknown;
    }
    virtual std::type_index GetMessageType() const noexcept {
      return typeid(void);
    }
    virtual int32_t GetScope() const noexcept { return -1; }
    virtual int32_t GetMode() const noexcept { return 0; }

    AccessGuard AcquireAccess() const {
      const auto& state = lifecycle_;
      if (!state) return {};
      std::shared_lock<std::shared_mutex> lock(state->mutex);
      return AccessGuard(state, std::move(lock), state->open);
    }

    AccessToken GetAccessToken() const {
      return AccessToken(lifecycle_);
    }

  protected:
    void BeginClose() noexcept {
      const auto state = lifecycle_;
      std::unique_lock<std::shared_mutex> lock(state->mutex);
      state->open = false;
    }

  private:
    std::shared_ptr<LifecycleState> lifecycle_{
        std::make_shared<LifecycleState>()};
};

class SubscriberChannelBase : public ChannelBase {
  public:
    ~SubscriberChannelBase() override = default;
    virtual bool IsUpdate(uint16_t msec) = 0;
    virtual bool SetCallbackEnabled(bool enabled) = 0;
    virtual bool IsCallbackEnabled() const noexcept = 0;
    virtual bool EnableCache(int capacity) = 0;
    virtual bool ClearCache() { return false; }
    virtual std::deque<std::shared_ptr<void>> GetCacheVoid(
        std::size_t num = 0) = 0;
};
}  // namespace Common

namespace Vexis {
using EndpointBase = Common::EndpointBase;
using CallbackEndpointBase = Common::CallbackEndpointBase;
using ChannelBase = Common::ChannelBase;
using SubscriberChannelBase = Common::SubscriberChannelBase;
}  // namespace Vexis

#endif  // VEXIS_BASE_CHANNEL_BASE_H_

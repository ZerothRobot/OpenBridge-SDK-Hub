#pragma once
#include "vexis/base/timeout.h"
#include "vexis/comms/runtime.h"
#include "vexis/comms/transport.h"
#include <cstddef>
#include <deque>
#include <memory>
#include <utility>
namespace Vexis::Comms {
namespace internal {
template<class T> struct EndpointDeleter {
  RuntimePtr runtime;
  void operator()(T* value) const { delete value; }
};
template<class T> using Endpoint = std::unique_ptr<T, EndpointDeleter<T>>;
template<class T, class... Args> Endpoint<T> MakeEndpoint(RuntimePtr runtime, Args&&... args) {
  return Endpoint<T>(new T(std::forward<Args>(args)...), {std::move(runtime)});
}

template<typename EndpointType>
class EndpointHandle {
 public:
  EndpointHandle(const EndpointHandle&) = delete;
  EndpointHandle& operator=(const EndpointHandle&) = delete;
  EndpointHandle() = default;
  EndpointHandle(EndpointHandle&&) noexcept = default;
  EndpointHandle& operator=(EndpointHandle&&) noexcept = default;

  bool Ok() const noexcept { return endpoint_ && endpoint_->Ok(); }
  std::string LastError() const {
    return endpoint_ ? endpoint_->LastError() : "endpoint is not initialized";
  }
  explicit operator bool() const noexcept { return Ok(); }
  void Close() {
    if (endpoint_) endpoint_->Close();
  }

 protected:
  explicit EndpointHandle(Endpoint<EndpointType> endpoint) noexcept
      : endpoint_(std::move(endpoint)) {}

  Endpoint<EndpointType> endpoint_;
};
}  // namespace internal

template<typename ChannelType>
class ChannelPublisher final
    : public internal::EndpointHandle<typename ChannelType::Publisher> {
  using Base = internal::EndpointHandle<typename ChannelType::Publisher>;

 public:
  using Message = typename ChannelType::Type;
  using Base::Base;

  bool Write(const Message& message) { return this->endpoint_->Write(message); }

  template<typename Endpoint = typename ChannelType::Publisher>
  auto Loan() -> decltype(std::declval<Endpoint&>().Loan()) {
    return this->endpoint_->Loan();
  }

  template<typename LoanType>
  auto Write(LoanType&& loan)
      -> decltype(std::declval<typename ChannelType::Publisher&>().Write(
          std::forward<LoanType>(loan))) {
    return this->endpoint_->Write(std::forward<LoanType>(loan));
  }
  float GetRate() { return this->endpoint_->GetRate(); }
  int GetMatchedCount() { return this->endpoint_->GetMatchedCount(); }
  std::string GetTopicName() const { return this->endpoint_->GetTopicName(); }

  operator Common::ChannelBase&() noexcept { return *this->endpoint_; }
  operator const Common::ChannelBase&() const noexcept { return *this->endpoint_; }

 private:
  ChannelPublisher(
      internal::RuntimePtr runtime,
      const std::string& topic,
      const typename ChannelType::PublisherOptions& options)
      : Base(internal::MakeEndpoint<typename ChannelType::Publisher>(
          std::move(runtime), topic, options)) {}

  friend class Channels;
};

template<typename ChannelType>
class ChannelSubscriber final
    : public internal::EndpointHandle<typename ChannelType::Subscriber> {
  using Base = internal::EndpointHandle<typename ChannelType::Subscriber>;

 public:
  using Message = typename ChannelType::Type;
  using Callback = typename ChannelType::Callback;
  using Base::Base;

  float GetRate() { return this->endpoint_->GetRate(); }
  int GetMatchedCount() { return this->endpoint_->GetMatchedCount(); }
  std::string GetTopicName() const { return this->endpoint_->GetTopicName(); }
  bool IsUpdate(uint16_t milliseconds) {
    return this->endpoint_->IsUpdate(milliseconds);
  }
  bool SetCallbackEnabled(bool enabled) {
    return this->endpoint_->SetCallbackEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return this->endpoint_->IsCallbackEnabled();
  }
  bool EnableCache(int capacity) { return this->endpoint_->EnableCache(capacity); }
  bool ClearCache() { return this->endpoint_->ClearCache(); }
  std::deque<std::shared_ptr<Message>> GetCache(std::size_t count = 0) {
    return this->endpoint_->GetCache(count);
  }

  operator Common::SubscriberChannelBase&() noexcept { return *this->endpoint_; }
  operator const Common::SubscriberChannelBase&() const noexcept {
    return *this->endpoint_;
  }

 private:
  ChannelSubscriber(
      internal::RuntimePtr runtime,
      Callback callback,
      const std::string& topic,
      const typename ChannelType::SubscriberOptions& options)
      : Base(internal::MakeEndpoint<typename ChannelType::Subscriber>(
          std::move(runtime), std::move(callback), topic, options)) {}

  friend class Channels;
};

class Channels {
 protected:
  template<typename ChannelType>
  static ChannelPublisher<ChannelType> MakePublisher(
      const internal::RuntimePtr& runtime,
      const std::string& topic,
      const typename ChannelType::PublisherOptions& options) {
    internal::RequireBackend(runtime, internal::Transport<ChannelType>::value);
    return ChannelPublisher<ChannelType>(runtime, runtime->topic(topic), options);
  }

  template<typename ChannelType>
  static ChannelSubscriber<ChannelType> MakeSubscriber(
      const internal::RuntimePtr& runtime,
      typename ChannelType::Callback callback,
      const std::string& topic,
      const typename ChannelType::SubscriberOptions& options) {
    internal::RequireBackend(runtime, internal::Transport<ChannelType>::value);
    return ChannelSubscriber<ChannelType>(
        runtime, std::move(callback), runtime->topic(topic), options);
  }
};

template<typename ServiceType>
class ServiceServer final
    : public internal::EndpointHandle<typename ServiceType::Server> {
  using Base = internal::EndpointHandle<typename ServiceType::Server>;

 public:
  using Request = typename ServiceType::ReqType;
  using Response = typename ServiceType::ResType;
  using Callback = typename ServiceType::Callback;
  using Base::Base;

  bool SetCallbackEnabled(bool enabled) {
    return this->endpoint_->SetCallbackEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return this->endpoint_->IsCallbackEnabled();
  }

 private:
  ServiceServer(
      internal::RuntimePtr runtime,
      Callback callback,
      const std::string& name,
      const typename ServiceType::ServerOptions& options)
      : Base(internal::MakeEndpoint<typename ServiceType::Server>(
          std::move(runtime), std::move(callback), name, options)) {}

  friend class Services;
};

template<typename ServiceType>
class ServiceClient final
    : public internal::EndpointHandle<typename ServiceType::Client> {
  using Base = internal::EndpointHandle<typename ServiceType::Client>;

 public:
  using Request = typename ServiceType::ReqType;
  using Response = typename ServiceType::ResType;
  using Base::Base;

  bool WaitForServer(
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout) {
    return this->endpoint_->WaitForServer(timeout);
  }
  std::shared_ptr<Response> Call(
      const Request& request,
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout) {
    return this->endpoint_->Call(request, timeout);
  }

 private:
  ServiceClient(internal::RuntimePtr runtime, const std::string& name,
                const typename ServiceType::ClientOptions& options)
      : Base(internal::MakeEndpoint<typename ServiceType::Client>(
          std::move(runtime), name, options)) {}

  friend class Services;
};

class Services {
 protected:
  template<typename ServiceType>
  static ServiceServer<ServiceType> MakeServer(
      const internal::RuntimePtr& runtime,
      typename ServiceType::Callback callback,
      const std::string& name,
      const typename ServiceType::ServerOptions& options) {
    internal::RequireBackend(runtime, internal::Transport<ServiceType>::value);
    return ServiceServer<ServiceType>(
        runtime, std::move(callback), runtime->topic(name), options);
  }

  template<typename ServiceType>
  static ServiceClient<ServiceType> MakeClient(
      const internal::RuntimePtr& runtime,
      const std::string& name,
      const typename ServiceType::ClientOptions& options = {}) {
    internal::RequireBackend(runtime, internal::Transport<ServiceType>::value);
    return ServiceClient<ServiceType>(runtime, runtime->topic(name), options);
  }
};

template<typename ActionType>
class ActionServer final
    : public internal::EndpointHandle<typename ActionType::Server> {
  using Base = internal::EndpointHandle<typename ActionType::Server>;

 public:
  using Goal = typename ActionType::Goal;
  using Result = typename ActionType::Result;
  using Feedback = typename ActionType::Feedback;
  using GoalCallback = typename ActionType::GoalCallback;
  using CancelCallback = typename ActionType::CancelCallback;
  using GoalContext = typename ActionType::ServerGoalContext;
  using CancelContext = typename ActionType::ServerCancelContext;
  using Base::Base;

  bool SetCallbackEnabled(bool enabled) {
    return this->endpoint_->SetCallbackEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return this->endpoint_->IsCallbackEnabled();
  }

 private:
  ActionServer(
      internal::RuntimePtr runtime,
      const GoalCallback& goal_callback,
      const CancelCallback& cancel_callback,
      const std::string& name,
      const typename ActionType::ServerOptions& options)
      : Base(internal::MakeEndpoint<typename ActionType::Server>(
          std::move(runtime), goal_callback, cancel_callback, name, options)) {}

  friend class Actions;
};

template<typename ActionType>
class ActionClient final
    : public internal::EndpointHandle<typename ActionType::Client> {
  using Base = internal::EndpointHandle<typename ActionType::Client>;

 public:
  using Goal = typename ActionType::Goal;
  using WrappedResult = typename ActionType::WrappedResult;
  using ResultCallback = typename ActionType::ResultCallback;
  using FeedbackCallback = typename ActionType::FeedbackCallback;
  using GoalHandlePtr = typename ActionType::GoalHandlePtr;
  using Base::Base;

  bool WaitForServer(
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout) {
    return this->endpoint_->WaitForServer(timeout);
  }
  GoalHandlePtr SendGoal(
      const Goal& goal,
      Vexis::Timeout request_timeout = Vexis::kDefaultServiceTimeout,
      Vexis::Timeout result_timeout = Vexis::kInfiniteTimeout) {
    return this->endpoint_->SendGoal(goal, request_timeout, result_timeout);
  }
  bool CancelGoal(
      const GoalHandlePtr& handle,
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout) {
    return this->endpoint_->CancelGoal(handle, timeout);
  }
  bool SetCallbackEnabled(bool enabled) {
    return this->endpoint_->SetCallbackEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return this->endpoint_->IsCallbackEnabled();
  }

 private:
  ActionClient(
      internal::RuntimePtr runtime,
      const ResultCallback& result_callback,
      const FeedbackCallback& feedback_callback,
      const std::string& name,
      const typename ActionType::ClientOptions& options)
      : Base(internal::MakeEndpoint<typename ActionType::Client>(
          std::move(runtime), name, result_callback, feedback_callback, options)) {}

  friend class Actions;
};

class Actions {
 protected:
  template<typename ActionType>
  static ActionServer<ActionType> MakeServer(
      const internal::RuntimePtr& runtime,
      const typename ActionType::GoalCallback& goal_callback,
      const typename ActionType::CancelCallback& cancel_callback,
      const std::string& name,
      const typename ActionType::ServerOptions& options = {}) {
    internal::RequireBackend(runtime, internal::Transport<ActionType>::value);
    return ActionServer<ActionType>(
        runtime, goal_callback, cancel_callback, runtime->topic(name), options);
  }

  template<typename ActionType>
  static ActionClient<ActionType> MakeClient(
      const internal::RuntimePtr& runtime,
      const typename ActionType::ResultCallback& result_callback,
      const typename ActionType::FeedbackCallback& feedback_callback,
      const std::string& name,
      const typename ActionType::ClientOptions& options = {}) {
    internal::RequireBackend(runtime, internal::Transport<ActionType>::value);
    return ActionClient<ActionType>(
        runtime, result_callback, feedback_callback, runtime->topic(name),
        options);
  }
};

}  // namespace Vexis::Comms

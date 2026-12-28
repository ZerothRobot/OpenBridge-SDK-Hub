#ifndef VEXIS_DETAIL_DDS_DDS_ACTION_CHANNEL_HPP_
#define VEXIS_DETAIL_DDS_DDS_ACTION_CHANNEL_HPP_

#include <algorithm>
#include <chrono>
#include <functional>
#include <random>

#include "vexis/detail/dds/dds_match_events.h"

namespace Vexis {
namespace detail {

#define VEXIS_ACTION_TEMPLATE                                              \
  template<typename SendGoalRequestType,                                  \
           typename SendGoalResponseType,                                 \
           typename GetResultRequestType,                                 \
           typename GetResultResponseType,                                \
           typename CancelGoalRequestType,                                \
           typename CancelGoalResponseType,                               \
           typename FeedbackMessageType,                                  \
           typename GoalStatusArrayType>

#define VEXIS_ACTION_CLASS                                                 \
  DDSActionEndpoint<SendGoalRequestType,                                    \
                   SendGoalResponseType,                                   \
                   GetResultRequestType,                                   \
                   GetResultResponseType,                                  \
                   CancelGoalRequestType,                                  \
                   CancelGoalResponseType,                                 \
                   FeedbackMessageType,                                    \
                   GoalStatusArrayType>

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::DeferredGetResultServer::DeferredGetResultServer(
    const RequestHandler& handler,
    const std::string& service_name,
    DDSScope scope)
    : response_publisher_(
          std::make_shared<Vexis::detail::DDSPublisher<GetResultResponseType>>(
              service_name + "Reply", PackChannelStyle(scope, ChannelMode::kDefault), "rr")),
      request_subscriber_(
          std::make_unique<
              Vexis::detail::DDSSubscriber<GetResultRequestType>>(
              handler,
              service_name + "Request",
              PackChannelStyle(scope, ChannelMode::kDefault), "rq", "")) {}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::DeferredGetResultServer::~DeferredGetResultServer() =
    default;

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::DeferredGetResultServer::Respond(
    const SampleIdentity& request_identity,
    const GetResultResponse& response) {
  SendDdsReply(response_publisher_, request_identity, response);
}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::AsyncOperationGuard::AsyncOperationGuard(
    std::shared_ptr<ActionLifetimeState> state)
    : state_(std::move(state)), owner_(AcquireAsyncOwner(state_)) {}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::AsyncOperationGuard::~AsyncOperationGuard() {
  if (owner_) ReleaseAsyncOwner(state_);
}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::DDSActionEndpoint(
    std::string action_name,
    const ResultCallback& result_handler,
    const FeedbackCallback& feedback_handler,
    const ClientOptions& options)
    : result_handler_(result_handler),
      feedback_handler_(feedback_handler) {
  {
    std::lock_guard<std::mutex> lock(lifetime_state_->mutex);
    lifetime_state_->owner = this;
  }
  if (!SupportsScope(options.scope)) {
    SetError("DDS Action scope must be kLocal, kLan, kNet or kTransport");
    return;
  }
  const auto base = NormalizeActionName(action_name);
  if (feedback_handler_) {
    const auto lifetime = lifetime_state_;
    DDSSubscriberOptions feedback_options;
    feedback_options.scope = options.scope;
    feedback_subscriber_ =
        std::make_unique<FeedbackSubscriber>(
            [lifetime](const FeedbackMessage& message) {
              AsyncOperationGuard operation(lifetime);
              if (operation) operation.Owner()->HandleFeedback(message);
            },
            base + "/_action/feedback",
            feedback_options);
  }
  send_goal_client_ = std::make_unique<SendGoalService>(
      base + "/_action/send_goal",
      typename SendGoalService::ClientOptions{options.scope});
  get_result_client_ = std::make_unique<GetResultService>(
      base + "/_action/get_result",
      typename GetResultService::ClientOptions{options.scope});
  cancel_goal_client_ = std::make_unique<CancelGoalService>(
      base + "/_action/cancel_goal",
      typename CancelGoalService::ClientOptions{options.scope});
  if (!Ok()) {
    SetError("DDS action client creation failed for '" + base + "'");
  }
}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::DDSActionEndpoint(
    const GoalCallback& goal_handler,
    const CancelCallback& cancel_handler,
    std::string action_name,
    const ServerOptions& options)
    : goal_handler_(goal_handler),
      cancel_handler_(cancel_handler),
      server_options_(options) {
  {
    std::lock_guard<std::mutex> lock(lifetime_state_->mutex);
    lifetime_state_->owner = this;
  }
  if (!SupportsScope(options.scope)) {
    SetError("DDS Action scope must be kLocal, kLan, kNet or kTransport");
    return;
  }
  const auto base = NormalizeActionName(action_name);
  const auto lifetime = lifetime_state_;

  auto bind_owner = [lifetime](auto fn) {
    return [lifetime, fn](auto&&... args) {
      AsyncOperationGuard operation(lifetime);
      if (operation) {
        (operation.Owner()->*fn)(std::forward<decltype(args)>(args)...);
      }
    };
  };

  typename SendGoalService::ServerOptions send_goal_options;
  send_goal_options.scope = options.scope;
  send_goal_server_.reset(new SendGoalService(
      bind_owner(&DDSActionEndpoint::HandleGoalRequest),
      bind_owner(&DDSActionEndpoint::StartGoal),
      base + "/_action/send_goal",
      send_goal_options));

  get_result_server_ = std::make_unique<DeferredGetResultServer>(
      bind_owner(&DDSActionEndpoint::HandleResultRequest),
      base + "/_action/get_result",
      options.scope);

  typename CancelGoalService::ServerOptions cancel_goal_options;
  cancel_goal_options.scope = options.scope;
  cancel_goal_server_.reset(new CancelGoalService(
      bind_owner(&DDSActionEndpoint::HandleCancelRequest),
      bind_owner(&DDSActionEndpoint::StartCancel),
      base + "/_action/cancel_goal",
      cancel_goal_options));

  feedback_publisher_ =
      std::make_unique<FeedbackPublisher>(
          base + "/_action/feedback",
          DDSPublisherOptions{
              options.scope,
              ChannelMode::kDefault});
  status_publisher_ =
      std::make_unique<StatusPublisher>(
          base + "/_action/status",
          DDSPublisherOptions{
              options.scope,
              ChannelMode::kStateGlobal});
  if (!Ok()) {
    SetError("DDS action server creation failed for '" + base + "'");
  }
}

VEXIS_ACTION_TEMPLATE
VEXIS_ACTION_CLASS::~DDSActionEndpoint() {
  Close();
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::Close() {
  std::call_once(close_once_, [this] {
    lifetime_state_->callback_gate.SetEnabled(false);
    {
      std::lock_guard<std::mutex> lock(lifetime_state_->mutex);
      lifetime_state_->shutdown = true;
    }
    DDSMatchEvents::Notify();
    if (get_result_client_) get_result_client_->ShutdownPendingCalls();

    {
      std::unique_lock<std::mutex> lock(lifetime_state_->mutex);
      const size_t current_callback =
          s_callback_state_ == lifetime_state_.get() ? 1U : 0U;
      lifetime_state_->cv.wait(lock, [this, current_callback] {
        return lifetime_state_->active_operations <= current_callback;
      });
      lifetime_state_->owner = nullptr;
    }
    lifetime_state_->cv.notify_all();

    send_goal_client_.reset();
    send_goal_server_.reset();
    get_result_client_.reset();
    get_result_server_.reset();
    cancel_goal_client_.reset();
    cancel_goal_server_.reset();
    feedback_publisher_.reset();
    feedback_subscriber_.reset();
    status_publisher_.reset();

    {
      std::lock_guard<std::mutex> lock(client_goals_mutex_);
      client_goals_.clear();
    }
    {
      std::lock_guard<std::mutex> lock(server_goals_mutex_);
      server_goals_.clear();
      pending_result_requests_.clear();
    }
  });
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::SetCallbackEnabled(bool enabled) {
  {
    std::lock_guard<std::mutex> lock(lifetime_state_->mutex);
    if (lifetime_state_->shutdown || !lifetime_state_->owner) {
      return false;
    }
  }
  return lifetime_state_->callback_gate.SetEnabled(enabled);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::IsCallbackEnabled() const noexcept {
  return lifetime_state_->callback_gate.IsEnabled();
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::WaitForServer(Vexis::Timeout timeout) {
  AsyncOperationGuard operation(lifetime_state_);
  if (!operation || !send_goal_client_ || !Ok()) {
    SetError("action client is not initialized");
    return false;
  }
  if (timeout < Vexis::Timeout::zero()) {
    SetError("timeout must not be negative");
    return false;
  }

  const auto stopped = [this] {
    std::lock_guard<std::mutex> lock(lifetime_state_->mutex);
    return lifetime_state_->shutdown;
  };
  bool services_ready = false;
  const auto matched = [&] {
    services_ready = send_goal_client_->IsServerMatched() &&
                     get_result_client_->IsServerMatched() &&
                     cancel_goal_client_->IsServerMatched();
    return services_ready &&
           (!feedback_subscriber_ || feedback_subscriber_->GetMatchedCount() > 0);
  };
  if (!DDSMatchEvents::Wait(timeout, matched, stopped)) {
    if (stopped()) {
      SetError("action client is shutting down");
    } else if (services_ready) {
      SetError("action feedback endpoint did not match before timeout");
    } else {
      SetError("action server did not become available before timeout");
    }
    return false;
  }
  SetError({});
  return true;
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::SendGoal(
    const Goal& goal,
    Vexis::Timeout request_timeout,
    Vexis::Timeout result_timeout)
    -> GoalHandlePtr {
  if (!send_goal_client_ || !Ok()) {
    SetError("action client is not initialized");
    return nullptr;
  }
  if (request_timeout < Vexis::Timeout::zero() ||
      result_timeout < Vexis::Timeout::zero()) {
    SetError("timeout must not be negative");
    return nullptr;
  }

  SendGoalRequest request;
  request.goal_id = GenerateGoalId();
  request.goal = goal;
  GoalHandlePtr handle(new GoalHandle());
  handle->goal_id_ = request.goal_id;
  // Feedback can arrive before Call() returns, including from ROS 2 servers.
  if (feedback_handler_) RegisterClientGoal(handle->goal_id_);
  struct GoalRegistration {
    DDSActionEndpoint* endpoint;
    const GoalId& goal_id;
    bool accepted{false};
    ~GoalRegistration() {
      if (!accepted && endpoint->feedback_handler_) {
        endpoint->ResolveClientGoal(goal_id, false);
      }
    }
  } registration{this, handle->goal_id_};
  auto response = send_goal_client_->Call(request, request_timeout);
  if (!response) {
    SetError(send_goal_client_->LastError());
    return nullptr;
  }
  if (!response->accepted) {
    SetError("goal was rejected by the action server");
    return nullptr;
  }

  registration.accepted = true;
  if (result_handler_) {
    StartResultWaiter(handle, result_timeout);
  } else if (feedback_handler_) {
    // Feedback-only clients do not request a result. Keep their bounded history.
    ResolveClientGoal(handle->goal_id_, true);
  }
  SetError({});
  return handle;
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::CancelGoal(
    const GoalHandlePtr& handle, Vexis::Timeout timeout) {
  if (!handle) {
    SetError("goal handle is null");
    return false;
  }
  if (!cancel_goal_client_ || !Ok()) {
    SetError("action client is not initialized");
    return false;
  }
  if (timeout < Vexis::Timeout::zero()) {
    SetError("timeout must not be negative");
    return false;
  }
  CancelGoalRequest request;
  request.goal_info.goal_id = handle->goal_id_;
  auto response = cancel_goal_client_->Call(request, timeout);
  const bool canceled =
      response && response->return_code == 0 &&
      !response->goals_canceling.empty();
  if (!response) {
    SetError(cancel_goal_client_->LastError());
  } else if (!canceled) {
    SetError("goal cancellation was rejected");
  } else {
    SetError({});
  }
  return canceled;
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::RegisterClientGoal(const GoalId& goal_id) {
  std::lock_guard<std::mutex> lock(client_goals_mutex_);
  client_goals_.push_back(ClientGoalState{goal_id});
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::ResolveClientGoal(const GoalId& goal_id, bool accepted) {
  constexpr size_t kMaxRetainedGoals = 128;
  std::lock_guard<std::mutex> lock(client_goals_mutex_);
  const auto goal = std::find_if(
      client_goals_.begin(), client_goals_.end(),
      [&goal_id](const ClientGoalState& item) {
        return SameGoalId(item.goal_id, goal_id);
      });
  if (goal == client_goals_.end()) return;
  if (!accepted) {
    client_goals_.erase(goal);
    return;
  }
  // Preserve late feedback in completion order. Never evict an outstanding
  // request or a goal still waiting for its result.
  std::rotate(goal, goal + 1, client_goals_.end());
  client_goals_.back().pending = false;
  if (client_goals_.size() <= kMaxRetainedGoals) return;
  const auto retained = std::count_if(
      client_goals_.begin(), client_goals_.end(),
      [](const ClientGoalState& item) { return !item.pending; });
  if (retained > static_cast<decltype(retained)>(kMaxRetainedGoals)) {
    client_goals_.erase(std::find_if(
        client_goals_.begin(), client_goals_.end(),
        [](const ClientGoalState& item) { return !item.pending; }));
  }
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::IsClientGoal(const GoalId& goal_id) {
  std::lock_guard<std::mutex> lock(client_goals_mutex_);
  return std::any_of(
      client_goals_.begin(), client_goals_.end(),
      [&goal_id](const ClientGoalState& item) {
        return SameGoalId(item.goal_id, goal_id);
      });
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::HandleFeedback(
    const FeedbackMessage& message) {
  const auto callback_ticket =
      lifetime_state_->callback_gate.Capture();
  if (feedback_handler_ &&
      (callback_ticket & 1U) != 0 &&
      IsClientGoal(message.goal_id) &&
      lifetime_state_->callback_gate.Allows(callback_ticket)) {
    const auto callback = feedback_handler_;
    ActiveCallbackGuard guard(lifetime_state_.get());
    try {
      callback(message.feedback);
    } catch (...) {
    }
  }
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::StartResultWaiter(
    const GoalHandlePtr& handle, Vexis::Timeout result_timeout) {
  GetResultRequest request;
  request.goal_id = handle->goal_id_;
  auto finish = [lifetime = lifetime_state_, callback = result_handler_,
                 goal_id = request.goal_id](
                    std::shared_ptr<GetResultResponse> response) {
    const auto ticket = lifetime->callback_gate.Capture();
    AsyncOperationGuard operation(lifetime);
    if (!operation) return;
    if (operation.Owner()->feedback_handler_) {
      operation.Owner()->ResolveClientGoal(goal_id, true);
    }
    WrappedResult wrapped;
    if (response && IsTerminalStatus(response->status)) {
      wrapped.code = ToResultCode(response->status);
      wrapped.result = response->result;
    }
    if (!lifetime->callback_gate.Allows(ticket)) return;
    ActiveCallbackGuard guard(lifetime.get());
    try {
      callback(wrapped);
    } catch (...) {
    }
  };
  if (!get_result_client_ ||
      !get_result_client_->CallAsync(request, result_timeout, finish)) {
    finish(nullptr);
  }
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::HandleGoalRequest(
    const SendGoalRequest& request, SendGoalResponse& response) {
  constexpr int8_t kAccepted = 1;
  constexpr size_t kMaxRetainedGoals = 128;

  const auto now = DDSManager::Now();
  auto stamp = response.stamp;
  stamp.sec = now.sec_;
  stamp.nanosec = now.nsec_;
  response.stamp = stamp;

  const auto callback_ticket =
      lifetime_state_->callback_gate.Capture();
  bool accepted =
      static_cast<bool>(goal_handler_) &&
      lifetime_state_->callback_gate.Allows(callback_ticket);
  if (accepted && server_options_.accept_goal) {
    try {
      accepted = server_options_.accept_goal(request.goal);
    } catch (...) {
      accepted = false;
    }
  }
  if (!accepted) {
    response.accepted = false;
    return;
  }

  auto state = std::make_shared<ServerGoalState>();
  state->handle.reset(new GoalHandle());
  state->handle->goal_id_ = request.goal_id;
  state->goal = request.goal;
  state->info.goal_id = request.goal_id;
  state->info.stamp = stamp;
  state->status = kAccepted;
  state->goal_callback_ticket = callback_ticket;

  const auto lifetime = lifetime_state_;
  const auto goal_id = request.goal_id;
  state->context = std::shared_ptr<ServerGoalContext>(
      new ServerGoalContext(
          [lifetime, goal_id](const Feedback& feedback) {
            AsyncOperationGuard operation(lifetime);
            return operation &&
                   operation.Owner()->PublishServerFeedback(
                       goal_id, feedback);
          },
          [lifetime, goal_id](
              const Result& result, ResultCode code) {
            AsyncOperationGuard operation(lifetime);
            return operation &&
                   operation.Owner()->FinishServerGoal(
                       goal_id, result, code);
          },
          [lifetime, goal_id]() {
            AsyncOperationGuard operation(lifetime);
            return operation &&
                   operation.Owner()->IsCancelRequested(goal_id);
          }));

  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    const bool duplicate = FindServerGoalLocked(request.goal_id) != nullptr;
    const std::size_t active_goals = static_cast<std::size_t>(
        std::count_if(
            server_goals_.begin(), server_goals_.end(),
            [](const std::shared_ptr<ServerGoalState>& goal) {
              return goal && !goal->terminal;
            }));
    if (duplicate ||
        (server_options_.max_concurrent_goals > 0 &&
         active_goals >= server_options_.max_concurrent_goals)) {
      response.accepted = false;
      return;
    }

    while (server_goals_.size() >= kMaxRetainedGoals) {
      const auto removable = std::find_if(
          server_goals_.begin(), server_goals_.end(),
          [](const std::shared_ptr<ServerGoalState>& goal) {
            return goal && goal->terminal;
          });
      if (removable == server_goals_.end()) break;
      const auto removed_id = (*removable)->handle->goal_id_;
      server_goals_.erase(removable);
      pending_result_requests_.erase(
          std::remove_if(
              pending_result_requests_.begin(),
              pending_result_requests_.end(),
              [&removed_id](const PendingResultRequest& pending) {
                return SameGoalId(pending.goal_id, removed_id);
              }),
          pending_result_requests_.end());
    }
    server_goals_.push_back(state);
  }
  response.accepted = true;
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::StartGoal(
    const SendGoalRequest& request,
    const SendGoalResponse& response,
    bool response_sent) {
  constexpr int8_t kAccepted = 1;
  constexpr int8_t kExecuting = 2;
  if (!response.accepted) return;

  auto state = FindServerGoal(request.goal_id);
  if (!state) return;
  if (!response_sent) {
    state->context->Abort();
    return;
  }

  WriteStatus(state->handle->goal_id_, kAccepted);
  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    if (!state->terminal) state->status = kExecuting;
  }
  WriteStatus(state->handle->goal_id_, kExecuting);

  const auto lifetime = lifetime_state_;
  const auto handler = goal_handler_;
  const auto callback_ticket = state->goal_callback_ticket;
  Vexis::ThreadRuntime::StartTrackedDetachedThread(
      "vexis-action",
      [lifetime, state, handler, callback_ticket]() {
        AsyncOperationGuard operation(lifetime);
        if (!operation) return;
        if (!lifetime->callback_gate.Allows(callback_ticket)) {
          state->context->Abort();
          return;
        }
        {
          ActiveCallbackGuard guard(lifetime.get());
          try {
            if (handler) handler(state->goal, *state->context);
          } catch (...) {
            state->context->Abort();
            return;
          }
        }
        if (!state->context->IsCancelRequested()) {
          state->context->Abort();
        }
      });
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::HandleResultRequest(
    SampleInfo info, const GetResultRequest& request) {
  GetResultResponse response;
  bool respond_now = false;
  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    const auto found = FindServerGoalLocked(request.goal_id);
    if (!found) {
      response.status = static_cast<int8_t>(ResultCode::kUnknown);
      respond_now = true;
    } else if (found->terminal) {
      response.status = found->status;
      response.result = found->result;
      respond_now = true;
    } else {
      pending_result_requests_.push_back(
          PendingResultRequest{
              request.goal_id, DdsReplyIdentity(info)});
    }
  }
  if (respond_now && get_result_server_) {
    get_result_server_->Respond(DdsReplyIdentity(info), response);
  }
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::HandleCancelRequest(
    const CancelGoalRequest& request, CancelGoalResponse& response) {
  constexpr int8_t kCanceling = 3;
  constexpr int8_t kErrorNone = 0;
  constexpr int8_t kErrorRejected = 1;
  constexpr int8_t kErrorUnknownGoalId = 2;
  constexpr int8_t kErrorGoalTerminated = 3;

  auto goals_canceling = response.goals_canceling;
  goals_canceling.clear();
  const auto callback_ticket =
      lifetime_state_->callback_gate.Capture();
  if (!lifetime_state_->callback_gate.Allows(callback_ticket)) {
    response.goals_canceling = goals_canceling;
    response.return_code = kErrorRejected;
    return;
  }
  std::vector<std::shared_ptr<ServerGoalState>> candidates;
  bool matched_active = false;
  bool matched_terminal = false;
  const auto& requested_id = request.goal_info.goal_id;
  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    for (const auto& state : server_goals_) {
      if (!state ||
          (!IsZeroGoalId(requested_id) &&
           !SameGoalId(state->handle->goal_id_, requested_id))) {
        continue;
      }
      if (state->terminal) {
        matched_terminal = true;
        continue;
      }
      matched_active = true;
      candidates.push_back(state);
    }
  }

  for (const auto& state : candidates) {
    bool accepted = true;
    if (server_options_.accept_cancel) {
      try {
        accepted = server_options_.accept_cancel(state->goal);
      } catch (...) {
        accepted = false;
      }
    }
    if (!accepted) continue;

    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    if (state->terminal || state->cancel_requested) continue;
    state->cancel_requested = true;
    state->status = kCanceling;
    state->cancel_callback_ticket = callback_ticket;
    goals_canceling.push_back(state->info);
  }
  response.goals_canceling = goals_canceling;
  if (!goals_canceling.empty()) {
    response.return_code = kErrorNone;
  } else if (matched_active) {
    response.return_code = kErrorRejected;
  } else if (matched_terminal) {
    response.return_code = kErrorGoalTerminated;
  } else {
    response.return_code = kErrorUnknownGoalId;
  }
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::StartCancel(
    const CancelGoalRequest&,
    const CancelGoalResponse& response,
    bool /*response_sent*/) {
  constexpr int8_t kCanceling = 3;
  // The goal already observes cancel_requested. Losing the acknowledgement
  // must not leave it permanently in CANCELING.
  if (response.return_code != 0) return;

  for (const auto& info : response.goals_canceling) {
    auto state = FindServerGoal(info.goal_id);
    if (!state) continue;
    {
      std::lock_guard<std::mutex> lock(server_goals_mutex_);
      if (state->terminal) continue;
    }
    WriteStatus(state->handle->goal_id_, kCanceling);

    const auto lifetime = lifetime_state_;
    const auto handler = cancel_handler_;
    const auto callback_ticket = state->cancel_callback_ticket;
    auto context = std::shared_ptr<ServerCancelContext>(
        new ServerCancelContext(state->context));
    Vexis::ThreadRuntime::StartTrackedDetachedThread(
        "vexis-action-cancel",
        [lifetime, state, context, handler, callback_ticket]() {
          AsyncOperationGuard operation(lifetime);
          if (!operation) return;
          if (lifetime->callback_gate.Allows(callback_ticket)) {
            ActiveCallbackGuard guard(lifetime.get());
            try {
              if (handler) handler(state->goal, *context);
            } catch (...) {
            }
          }
          context->Canceled();
        });
  }
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::FindServerGoalLocked(const GoalId& goal_id)
    -> std::shared_ptr<ServerGoalState> {
  const auto found = std::find_if(
      server_goals_.begin(), server_goals_.end(),
      [&goal_id](const std::shared_ptr<ServerGoalState>& goal) {
        return goal && SameGoalId(goal->handle->goal_id_, goal_id);
      });
  return found == server_goals_.end() ? nullptr : *found;
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::FindServerGoal(const GoalId& goal_id)
    -> std::shared_ptr<ServerGoalState> {
  std::lock_guard<std::mutex> lock(server_goals_mutex_);
  return FindServerGoalLocked(goal_id);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::PublishServerFeedback(
    const GoalId& goal_id, const Feedback& feedback) {
  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    const auto found = FindServerGoalLocked(goal_id);
    if (!found || found->terminal || found->cancel_requested) {
      return false;
    }
  }
  return WriteFeedback(goal_id, feedback);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::FinishServerGoal(
    const GoalId& goal_id, const Result& result, ResultCode code) {
  std::vector<SampleIdentity> pending;
  const auto status = static_cast<int8_t>(code);
  {
    std::lock_guard<std::mutex> lock(server_goals_mutex_);
    const auto found = FindServerGoalLocked(goal_id);
    if (!found || found->terminal) {
      return false;
    }
    if (found->cancel_requested && code == ResultCode::kSucceeded) {
      return false;
    }
    found->result = result;
    found->status = status;
    found->terminal = true;

    for (auto it = pending_result_requests_.begin();
         it != pending_result_requests_.end();) {
      if (SameGoalId(it->goal_id, goal_id)) {
        pending.push_back(it->request_identity);
        it = pending_result_requests_.erase(it);
      } else {
        ++it;
      }
    }
  }

  GetResultResponse response;
  response.status = status;
  response.result = result;
  if (get_result_server_) {
    for (const auto& identity : pending) {
      get_result_server_->Respond(identity, response);
    }
  }
  return WriteStatus(goal_id, status);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::IsCancelRequested(const GoalId& goal_id) {
  std::lock_guard<std::mutex> lock(server_goals_mutex_);
  const auto found = FindServerGoalLocked(goal_id);
  return found && found->cancel_requested;
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::WriteStatus(
    const GoalId& goal_id, int8_t status) {
  if (!status_publisher_) return false;
  GoalStatus goal_status;
  goal_status.goal_info.goal_id = goal_id;
  goal_status.status = status;
  GoalStatusArray status_array;
  status_array.status_list = std::vector<GoalStatus>{goal_status};
  return status_publisher_->Write(status_array);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::WriteFeedback(
    const GoalId& goal_id, const Feedback& feedback) {
  if (!feedback_publisher_) return false;
  FeedbackMessage message;
  message.goal_id = goal_id;
  message.feedback = feedback;
  return feedback_publisher_->Write(message);
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::Ok() const noexcept {
  const bool client =
      send_goal_client_ && send_goal_client_->Ok() &&
      get_result_client_ && get_result_client_->Ok() &&
      cancel_goal_client_ && cancel_goal_client_->Ok() &&
      (!feedback_handler_ ||
       (feedback_subscriber_ && feedback_subscriber_->Ok()));
  const bool server =
      send_goal_server_ && send_goal_server_->Ok() &&
      get_result_server_ && get_result_server_->Ok() &&
      cancel_goal_server_ && cancel_goal_server_->Ok() &&
      feedback_publisher_ && feedback_publisher_->Ok() &&
      status_publisher_ && status_publisher_->Ok();
  return client || server;
}

VEXIS_ACTION_TEMPLATE
std::string VEXIS_ACTION_CLASS::LastError() const {
  std::lock_guard<std::mutex> lock(error_mutex_);
  return last_error_;
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::SetError(std::string error) const {
  std::lock_guard<std::mutex> lock(error_mutex_);
  last_error_ = std::move(error);
}

VEXIS_ACTION_TEMPLATE
std::string VEXIS_ACTION_CLASS::NormalizeActionName(
    const std::string& action_name) {
  if (action_name.empty()) return "default_action";
  if (action_name.size() > 1 && action_name.back() == '/') {
    return action_name.substr(0, action_name.size() - 1);
  }
  return action_name;
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::GenerateGoalId() -> GoalId {
  GoalId goal_id;
  using RandomByte =
      std::independent_bits_engine<std::mt19937, 8, unsigned int>;
  static std::mutex random_mutex;
  static RandomByte random_bytes(std::random_device{}());
  std::lock_guard<std::mutex> lock(random_mutex);
  std::generate(
      goal_id.uuid.begin(), goal_id.uuid.end(),
      std::ref(random_bytes));
  return goal_id;
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::SameGoalId(
    const GoalId& lhs, const GoalId& rhs) {
  return lhs.uuid == rhs.uuid;
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::IsZeroGoalId(const GoalId& goal_id) {
  return std::all_of(
      goal_id.uuid.begin(), goal_id.uuid.end(),
      [](const auto value) { return value == 0; });
}

VEXIS_ACTION_TEMPLATE
bool VEXIS_ACTION_CLASS::IsTerminalStatus(int8_t status) {
  return status == static_cast<int8_t>(ResultCode::kSucceeded) ||
         status == static_cast<int8_t>(ResultCode::kCanceled) ||
         status == static_cast<int8_t>(ResultCode::kAborted);
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::ToResultCode(int8_t status) -> ResultCode {
  switch (status) {
    case static_cast<int8_t>(ResultCode::kSucceeded):
      return ResultCode::kSucceeded;
    case static_cast<int8_t>(ResultCode::kCanceled):
      return ResultCode::kCanceled;
    case static_cast<int8_t>(ResultCode::kAborted):
      return ResultCode::kAborted;
    default:
      return ResultCode::kUnknown;
  }
}

VEXIS_ACTION_TEMPLATE
auto VEXIS_ACTION_CLASS::AcquireAsyncOwner(
    const std::shared_ptr<ActionLifetimeState>& state)
    -> DDSActionEndpoint* {
  if (!state) return nullptr;
  std::lock_guard<std::mutex> lock(state->mutex);
  if (state->shutdown || !state->owner) return nullptr;
  ++state->active_operations;
  return state->owner;
}

VEXIS_ACTION_TEMPLATE
void VEXIS_ACTION_CLASS::ReleaseAsyncOwner(
    const std::shared_ptr<ActionLifetimeState>& state) {
  if (!state) return;
  bool should_notify = false;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->active_operations > 0) {
      --state->active_operations;
    }
    should_notify = state->shutdown;
  }
  if (should_notify) {
    state->cv.notify_all();
  }
}

#undef VEXIS_ACTION_CLASS
#undef VEXIS_ACTION_TEMPLATE

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_ACTION_CHANNEL_HPP_

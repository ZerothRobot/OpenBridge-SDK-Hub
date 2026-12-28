#ifndef VEXIS_DETAIL_DDS_DDS_SERVICE_CHANNEL_HPP_
#define VEXIS_DETAIL_DDS_DDS_SERVICE_CHANNEL_HPP_

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "vexis/detail/dds/dds_match_events.h"

namespace Vexis {
namespace detail {

template<typename RequestType, typename ResponseType>
DDSServiceEndpoint<RequestType, ResponseType>::DDSServiceEndpoint(
    std::string service_name,
    const ClientOptions& options) {
  if (!SupportsScope(options.scope)) {
    SetError("DDS Service scope must be kLocal, kLan, kNet or kTransport");
    return;
  }
  const auto style = PackChannelStyle(options.scope, ChannelMode::kDefault);
  // Announce the reply reader before the request writer so remote ROS 2 servers
  // are more likely to match the reply side before receiving the first request.
  this->response_subscriber_ =
      std::make_unique<Vexis::detail::DDSSubscriber<ResponseType>>(
      [this](eprosima::fastdds::dds::SampleInfo info, const ResType& data) {
        this->ResponseCall(std::move(info), data);
      },
      service_name + "Reply", style, "rr", "");

  this->request_publisher_ =
      std::make_unique<Vexis::detail::DDSPublisher<RequestType>>(
      service_name + "Request", style, "rq");
  if (!Ok()) {
    SetError("DDS service client creation failed for '" + service_name + "'");
    return;
  }

  auto& state = *client_call_state_;
  std::lock_guard<std::mutex> lock(state.mutex);
  state.request_writer_guid = request_publisher_->GetGuid();
  state.response_reader_guid = response_subscriber_->GetGuid();
}

template<typename RequestType, typename ResponseType>
DDSServiceEndpoint<RequestType, ResponseType>::DDSServiceEndpoint(
    Callback handler,
    std::string service_name,
    const ServerOptions& options)
    : DDSServiceEndpoint(std::move(handler), {}, std::move(service_name), options) {}

template<typename RequestType, typename ResponseType>
DDSServiceEndpoint<RequestType, ResponseType>::DDSServiceEndpoint(
    Callback handler, ResponseSentCallback after_send,
    std::string service_name, const ServerOptions& options)
    : handler_(std::move(handler)), response_sent_handler_(std::move(after_send)) {
  if (!SupportsScope(options.scope)) {
    SetError("DDS Service scope must be kLocal, kLan, kNet or kTransport");
    return;
  }
  const auto style = PackChannelStyle(options.scope, ChannelMode::kDefault);
  this->response_publisher_ =
      std::make_shared<Vexis::detail::DDSPublisher<ResponseType>>(
      service_name + "Reply", style, "rr");
  this->request_subscriber_ =
      std::make_unique<Vexis::detail::DDSSubscriber<RequestType>>(
      [this](eprosima::fastdds::dds::SampleInfo info, const ReqType& data) {
        this->RequestCall(std::move(info), data);
      },
      service_name + "Request", style,
      "rq", "", options.callback_qos);

  if (!this->request_subscriber_ || !this->response_publisher_) {
    this->handler_ = nullptr;
    this->response_sent_handler_ = nullptr;
  }
  if (!Ok()) {
    SetError("DDS service server creation failed for '" + service_name + "'");
  }
}

template<typename RequestType, typename ResponseType>
DDSServiceEndpoint<RequestType, ResponseType>::~DDSServiceEndpoint() {
  this->Close();
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::Close() {
  std::call_once(this->close_once_, [this] {
    this->ShutdownPendingCalls();
    this->request_publisher_.reset();
    auto request_subscriber = std::move(this->request_subscriber_);
    if (request_subscriber &&
        request_subscriber->IsCurrentCallbackThread()) {
      RetireBackend(std::move(request_subscriber));
    } else {
      request_subscriber.reset();
    }
    this->response_publisher_.reset();
    auto response_subscriber = std::move(this->response_subscriber_);
    if (response_subscriber &&
        response_subscriber->IsCurrentCallbackThread()) {
      RetireBackend(std::move(response_subscriber));
    } else {
      response_subscriber.reset();
    }
  });
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::SetCallbackEnabled(
    bool enabled) {
  return this->request_subscriber_ &&
         this->request_subscriber_->SetCallbackEnabled(enabled);
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::
    IsCallbackEnabled() const noexcept {
  return this->request_subscriber_ &&
         this->request_subscriber_->IsCallbackEnabled();
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::IsServerMatched() const {
  if (request_publisher_->GetMatchedCount() == 0 ||
      response_subscriber_->GetMatchedCount() == 0) return false;
  const auto req_peers = request_publisher_->GetMatchedGuids();
  const auto rep_peers = response_subscriber_->GetMatchedGuids();
  // Request and reply endpoints must belong to the same participant.
  for (const auto& req : req_peers) {
    for (const auto& rep : rep_peers) {
      if (req.guidPrefix == rep.guidPrefix) return true;
    }
  }
  return false;
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::WaitForServer(
    Vexis::Timeout timeout) {
  SetError({});
  CallGuard guard{this};
  if (!guard) {
    SetError("DDS service client is unavailable or shutting down");
    return false;
  }
  if (this->request_subscriber_) return true;
  if (!Ok()) {
    SetError("DDS service client is not initialized");
    return false;
  }
  if (timeout.count() < 0 && !Vexis::IsInfiniteTimeout(timeout)) {
    SetError("DDS service timeout must not be negative");
    return false;
  }

  const auto stopped = [this] {
    return client_call_state_->shutting_down.load(std::memory_order_acquire);
  };
  if (DDSMatchEvents::Wait(timeout, [this] { return IsServerMatched(); }, stopped)) {
    return true;
  }
  SetError(stopped() ? "DDS service client is shutting down"
                     : "Timed out waiting for DDS service");
  return false;
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::CancelTimeoutTask(
    CallContext& ctx) noexcept {
  const auto task = ctx.timeout_task.exchange(
      Vexis::detail::kInvalidScheduledTaskId,
      std::memory_order_acq_rel);
  if (task != Vexis::detail::kInvalidScheduledTaskId) {
    Vexis::detail::CancelScheduledTask(task);
  }
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::SendRequest(
    const ReqType& req,
    const std::shared_ptr<CallContext>& ctx,
    eprosima::fastdds::rtps::SampleIdentity* out_identity,
    bool* out_completed_early) {
  *out_completed_early = false;
  const auto state = this->client_call_state_;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->shutting_down.load(std::memory_order_acquire)) {
      SetError("DDS service client is shutting down");
      return false;
    }
    ++state->writes_in_progress;
  }

  eprosima::fastdds::rtps::WriteParams write_params;
  // ROS 2 uses the request's related identity to advertise the reply reader.
  write_params.related_sample_identity().writer_guid() =
      state->response_reader_guid;
  const bool write_ok =
      this->request_publisher_->WriteWithParam(&req, write_params);
  *out_identity = write_params.sample_identity();
  std::function<void(std::shared_ptr<ResType>)> immediate_callback;
  std::shared_ptr<ResType> immediate_result;
  {
    std::lock_guard<std::mutex> lock(state->mutex);
    if (state->writes_in_progress > 0) --state->writes_in_progress;
    if (!write_ok || state->shutting_down.load(std::memory_order_acquire)) {
      if (state->writes_in_progress == 0) state->early_responses.clear();
      SetError(write_ok ? "DDS service client is shutting down"
                        : "Failed to publish DDS service request");
      return false;
    }

    auto early = std::find_if(
        state->early_responses.begin(), state->early_responses.end(),
        [out_identity](const auto& item) {
          return item.first == *out_identity;
        });
    if (early != state->early_responses.end()) {
      ctx->result = std::move(*early->second);
      ctx->is_available = true;
      if (early + 1 != state->early_responses.end()) {
        *early = std::move(state->early_responses.back());
      }
      state->early_responses.pop_back();
      *out_completed_early = true;
      if (ctx->asynchronous) {
        immediate_callback = std::move(ctx->async_callback);
        immediate_result = std::shared_ptr<ResType>(ctx, &ctx->result);
      }
    } else {
      state->pending_calls.emplace_back(*out_identity, ctx);
    }
    if (state->writes_in_progress == 0) state->early_responses.clear();
  }

  if (immediate_callback) {
    try {
      immediate_callback(std::move(immediate_result));
    } catch (...) {
    }
  }
  return true;
}

template<typename RequestType, typename ResponseType>
std::shared_ptr<typename DDSServiceEndpoint<RequestType, ResponseType>::ResType>
DDSServiceEndpoint<RequestType, ResponseType>::Call(
    const ReqType& req,
    Vexis::Timeout timeout) {
  SetError({});
  if (timeout.count() < 0 && !Vexis::IsInfiniteTimeout(timeout)) {
    SetError("DDS service timeout must not be negative");
    return nullptr;
  }
  CallGuard call_guard{this};
  if (!call_guard || !this->request_publisher_) {
    SetError("DDS service client is unavailable or shutting down");
    return nullptr;
  }

  auto ctx = std::make_shared<CallContext>();

  eprosima::fastdds::rtps::SampleIdentity req_identity;
  bool completed_early = false;
  if (!SendRequest(req, ctx, &req_identity, &completed_early)) {
    return nullptr;
  }
  if (completed_early) {
    auto* addr = &ctx->result;
    return std::shared_ptr<ResType>(std::move(ctx), addr);
  }

  bool success = true;
  bool is_available = false;
  bool cancelled = false;
  {
    std::unique_lock<std::mutex> lock(ctx->mtx);
    auto done = [&ctx] { return ctx->is_available || ctx->cancelled; };
    if (!Vexis::IsInfiniteTimeout(timeout)) {
      success = ctx->cv.wait_for(lock, timeout, done);
    } else {
      ctx->cv.wait(lock, done);
    }
    is_available = ctx->is_available;
    cancelled = ctx->cancelled;
  }

  if (!is_available) {
    const auto state = this->client_call_state_;
    std::lock_guard<std::mutex> map_lock(state->mutex);
    auto it = std::find_if(
        state->pending_calls.begin(), state->pending_calls.end(),
        [&req_identity](const auto& item) {
          return item.first == req_identity;
        });
    if (it != state->pending_calls.end()) {
      if (it + 1 != state->pending_calls.end()) {
        *it = std::move(state->pending_calls.back());
      }
      state->pending_calls.pop_back();
    }
  }

  if (!success) {
    SetError("DDS service call timed out");
    return nullptr;
  }
  if (cancelled || !is_available) {
    SetError("DDS service call was cancelled");
    return nullptr;
  }
  auto* addr = &ctx->result;
  return std::shared_ptr<ResType>(std::move(ctx), addr);
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::CallAsync(
    const ReqType& req,
    Vexis::Timeout timeout,
    std::function<void(std::shared_ptr<ResType>)> callback) {
  if (!callback ||
      (timeout.count() < 0 && !Vexis::IsInfiniteTimeout(timeout))) {
    return false;
  }
  CallGuard call_guard{this};
  if (!call_guard || !this->request_publisher_) return false;

  const auto state = this->client_call_state_;
  auto ctx = std::make_shared<CallContext>();
  ctx->async_callback = std::move(callback);
  ctx->asynchronous = true;

  eprosima::fastdds::rtps::SampleIdentity request_identity;
  bool completed_early = false;
  if (!SendRequest(req, ctx, &request_identity, &completed_early)) {
    return false;
  }
  if (completed_early || Vexis::IsInfiniteTimeout(timeout)) return true;

  auto cancel_async = [state, ctx, request_identity]() {
    std::function<void(std::shared_ptr<ResType>)> cb;
    {
      std::lock_guard<std::mutex> lock(state->mutex);
      auto found = std::find_if(
          state->pending_calls.begin(), state->pending_calls.end(),
          [&request_identity](const auto& item) {
            return item.first == request_identity;
          });
      if (found == state->pending_calls.end() || found->second != ctx) {
        return;
      }
      if (found + 1 != state->pending_calls.end()) {
        *found = std::move(state->pending_calls.back());
      }
      state->pending_calls.pop_back();
    }
    {
      std::lock_guard<std::mutex> lock(ctx->mtx);
      if (ctx->is_available || ctx->cancelled) return;
      ctx->cancelled = true;
      cb = std::move(ctx->async_callback);
    }
    ctx->timeout_task.store(
        Vexis::detail::kInvalidScheduledTaskId,
        std::memory_order_release);
    if (cb) {
      try {
        cb(nullptr);
      } catch (...) {
      }
    }
  };

  Vexis::detail::ScheduledTaskOptions options;
  options.execute_time = std::chrono::steady_clock::now() + timeout;
  options.execution = Vexis::detail::ScheduledTaskExecution::kSerial;
  const auto timeout_task = Vexis::detail::ScheduleTask(
      std::move(options), cancel_async);

  if (timeout_task == Vexis::detail::kInvalidScheduledTaskId) {
    cancel_async();
    return true;
  }

  ctx->timeout_task.store(timeout_task, std::memory_order_release);
  bool already_completed = false;
  {
    std::lock_guard<std::mutex> lock(ctx->mtx);
    already_completed = ctx->is_available || ctx->cancelled;
  }
  if (already_completed) {
    CancelTimeoutTask(*ctx);
  }
  return true;
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::Ok() const noexcept {
  const bool client_ok =
      request_publisher_ && request_publisher_->Ok() &&
      response_subscriber_ && response_subscriber_->Ok();
  const bool server_ok =
      request_subscriber_ && request_subscriber_->Ok() &&
      response_publisher_ && response_publisher_->Ok();
  return !client_call_state_->shutting_down.load(std::memory_order_acquire) &&
         (client_ok || server_ok);
}

template<typename RequestType, typename ResponseType>
std::string DDSServiceEndpoint<RequestType, ResponseType>::LastError() const {
  if (!has_error_.load(std::memory_order_acquire)) return {};
  std::lock_guard<std::mutex> lock(error_mutex_);
  return last_error_;
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::SetError(
    std::string error) const {
  if (error.empty() && !has_error_.load(std::memory_order_relaxed)) {
    return;
  }
  std::lock_guard<std::mutex> lock(error_mutex_);
  has_error_.store(!error.empty(), std::memory_order_release);
  last_error_ = std::move(error);
}

template<typename RequestType, typename ResponseType>
bool DDSServiceEndpoint<RequestType, ResponseType>::BeginCall() noexcept {
  uint64_t current = this->call_state_.load(std::memory_order_relaxed);
  while ((current & kCallShuttingDown) == 0) {
    if (this->call_state_.compare_exchange_weak(
            current, current + kActiveCallUnit,
            std::memory_order_acquire, std::memory_order_relaxed)) {
      return true;
    }
  }
  return false;
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::EndCall() noexcept {
  const uint64_t previous =
      this->call_state_.fetch_sub(kActiveCallUnit, std::memory_order_acq_rel);
  if (previous == (kCallShuttingDown | kActiveCallUnit)) {
    std::lock_guard<std::mutex> lock(this->call_lifecycle_mutex_);
    this->client_call_state_->calls_drained = true;
    this->call_lifecycle_cv_.notify_all();
  }
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::ShutdownPendingCalls() {
  const auto state = this->client_call_state_;
  const bool draining = (this->call_state_.fetch_or(
      kCallShuttingDown, std::memory_order_acq_rel) & ~kCallShuttingDown) != 0;
  state->shutting_down.store(true, std::memory_order_release);
  if (draining) DDSMatchEvents::Notify();

  std::vector<std::shared_ptr<CallContext>> pending;
  {
    std::lock_guard<std::mutex> map_lock(state->mutex);
    pending.reserve(state->pending_calls.size());
    for (auto& call : state->pending_calls) {
      pending.push_back(std::move(call.second));
    }
    state->pending_calls.clear();
    state->early_responses.clear();
  }
  for (const auto& ctx : pending) {
    if (!ctx) continue;
    std::function<void(std::shared_ptr<ResType>)> callback;
    {
      std::lock_guard<std::mutex> lock(ctx->mtx);
      ctx->cancelled = true;
      if (ctx->asynchronous) callback = std::move(ctx->async_callback);
    }
    ctx->cv.notify_all();
    CancelTimeoutTask(*ctx);
    if (callback) {
      try {
        callback(nullptr);
      } catch (...) {
      }
    }
  }

  if (draining) {
    // The counter reaches zero before the final EndCall acquires this lock.
    // Wait for that handoff before Close can destroy the mutex and condition.
    std::unique_lock<std::mutex> lock(this->call_lifecycle_mutex_);
    this->call_lifecycle_cv_.wait(lock, [&state] { return state->calls_drained; });
  }
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::ResponseCall(
    eprosima::fastdds::dds::SampleInfo info,
    const ResType& data) {
  std::shared_ptr<CallContext> target_ctx;
  std::function<void(std::shared_ptr<ResType>)> async_callback;
  std::shared_ptr<ResType> async_result;

  {
    const auto state = this->client_call_state_;
    std::lock_guard<std::mutex> map_lock(state->mutex);
    auto rel_id = info.related_sample_identity;
    // ROS 2 may associate the reply with the reader instead of the request writer.
    if (rel_id.writer_guid() == state->response_reader_guid) {
      rel_id.writer_guid() = state->request_writer_guid;
    }
    if (rel_id.writer_guid() != state->request_writer_guid) return;
    auto it = std::find_if(
        state->pending_calls.begin(), state->pending_calls.end(),
        [&rel_id](const auto& item) { return item.first == rel_id; });
    if (it != state->pending_calls.end()) {
      target_ctx = std::move(it->second);
      if (it + 1 != state->pending_calls.end()) {
        *it = std::move(state->pending_calls.back());
      }
      state->pending_calls.pop_back();
    } else if (state->writes_in_progress > 0 &&
               !state->shutting_down.load(std::memory_order_acquire)) {
      auto early = std::find_if(
          state->early_responses.begin(), state->early_responses.end(),
          [&rel_id](const auto& item) { return item.first == rel_id; });
      if (early != state->early_responses.end()) {
        *early->second = data;
      } else {
        state->early_responses.emplace_back(
            rel_id, std::make_shared<ResType>(data));
      }
    }
  }

  if (target_ctx) {
    {
      std::lock_guard<std::mutex> lock(target_ctx->mtx);
      if (!target_ctx->cancelled && !target_ctx->is_available) {
        target_ctx->result = data;
        target_ctx->is_available = true;
        if (target_ctx->asynchronous) {
          async_result =
              std::shared_ptr<ResType>(target_ctx, &target_ctx->result);
          async_callback = std::move(target_ctx->async_callback);
        }
        target_ctx->cv.notify_one();
      }
    }
    CancelTimeoutTask(*target_ctx);
    if (async_callback) {
      try {
        async_callback(std::move(async_result));
      } catch (...) {
      }
    }
  }
}

// Humble advertises its response reader on the request. Older clients use
// only the request writer identity; keep that path and the request sequence.
inline auto DdsReplyIdentity(const eprosima::fastdds::dds::SampleInfo& info) {
  auto id = info.sample_identity;
  const auto& reader = info.related_sample_identity.writer_guid();
  if (reader.entityId.is_reader()) id.writer_guid() = reader;
  return id;
}

template<typename Pub, typename Req = std::nullptr_t>
void SendDdsReply(const std::shared_ptr<DDSPublisher<Pub>>& publisher,
    const eprosima::fastdds::rtps::SampleIdentity& id, const typename Pub::type& response,
    const Req& request = nullptr,
    const std::function<void(const Req&, const typename Pub::type&, bool)>& after = {}) {
  auto write = [id](auto& pub, const auto& data) {
    eprosima::fastdds::rtps::WriteParams params;
    params.related_sample_identity(id);
    const bool ok = pub.WriteWithParam(&data, params);
    if (!ok) std::cerr << "[DDS Service] failed to write reply\n";
    return ok;
  };
  const auto& target = id.writer_guid();
  const auto& matches = publisher->ReplyMatches();
  bool ready = target == eprosima::fastdds::rtps::GUID_t::unknown() ||
               !matches || matches->Contains(target);
  if (!ready) {
    // Re-check Fast DDS directly on the slow path in case match status coalesced.
    for (const auto& guid : publisher->GetMatchedGuids()) {
      if (DDSReplyMatches::MatchesTarget(guid, target)) {
        matches->Update(guid, true);
        ready = true;
        break;
      }
    }
  }
  if (ready) {
    const bool sent = write(*publisher, response);
    if (after) after(request, response, sent);
    return;
  }
  // Copy only on the unmatched slow path; never keep the writer alive from its queue.
  matches->WhenMatched(target,
      [weak = std::weak_ptr<DDSPublisher<Pub>>(publisher), write, after,
       data = std::make_shared<typename Pub::type>(response),
       req = after ? std::make_shared<Req>(request) : nullptr](bool matched) {
        auto pub = weak.lock();
        const bool sent = matched && pub && write(*pub, *data);
        if (after) after(*req, *data, sent);
      });
}

template<typename RequestType, typename ResponseType>
void DDSServiceEndpoint<RequestType, ResponseType>::RequestCall(
    eprosima::fastdds::dds::SampleInfo info,
    const ReqType& data) {
  // Keep everything used after the user callback independent from the
  // endpoint object. The callback is allowed to Close() or destroy its server.
  auto response_publisher = this->response_publisher_;
  const auto handler = this->handler_;
  const auto response_sent_handler = this->response_sent_handler_;
  if (!response_publisher) return;

  const auto respond = [&](ResType& response) {
    if (handler) handler(data, response);
    SendDdsReply(response_publisher, DdsReplyIdentity(info), response, data, response_sent_handler);
  };

  if constexpr (sizeof(ResType) <= 64U * 1024U) {
    ResType response{};
    respond(response);
  } else {
    void* raw_response = response_publisher->CreateSample();
    if (!raw_response) return;
    auto deleter = [response_publisher](ResType* response) {
      if (response) response_publisher->DeleteSample(response);
    };
    std::unique_ptr<ResType, decltype(deleter)> response_data(
        static_cast<ResType*>(raw_response), deleter);

    respond(*response_data);
  }
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_SERVICE_CHANNEL_HPP_

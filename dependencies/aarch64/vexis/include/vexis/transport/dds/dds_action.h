#ifndef VEXIS_CHANNEL_DDS_ACTION_H_
#define VEXIS_CHANNEL_DDS_ACTION_H_

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "vexis/base/managed_thread.h"
#include "vexis/base/timeout.h"
#include "vexis/transport/dds/dds_service.h"

namespace Vexis {
namespace detail {

template<typename SendGoalRequestType,
         typename SendGoalResponseType,
         typename GetResultRequestType,
         typename GetResultResponseType,
         typename CancelGoalRequestType,
         typename CancelGoalResponseType,
         typename FeedbackMessageType,
         typename GoalStatusArrayType>
class DDSActionEndpoint : public Common::CallbackEndpointBase {
 private:
  using SendGoalRequest = typename SendGoalRequestType::type;
  using SendGoalResponse = typename SendGoalResponseType::type;
  using GetResultRequest = typename GetResultRequestType::type;
  using GetResultResponse = typename GetResultResponseType::type;
  using CancelGoalRequest = typename CancelGoalRequestType::type;
  using CancelGoalResponse = typename CancelGoalResponseType::type;
  using FeedbackMessage = typename FeedbackMessageType::type;
  using GoalStatusArray = typename GoalStatusArrayType::type;
  using GoalId = typename std::remove_reference<
      decltype(std::declval<SendGoalRequest&>().goal_id)>::type;
  using GoalStatus = typename std::remove_reference<
      decltype(std::declval<GoalStatusArray&>().status_list)>::type::value_type;
  using GoalInfo = typename std::remove_reference<
      decltype(std::declval<GoalStatus&>().goal_info)>::type;
  using SampleInfo = eprosima::fastdds::dds::SampleInfo;
  using SampleIdentity = eprosima::fastdds::rtps::SampleIdentity;

 public:
  using Goal = typename std::remove_reference<
      decltype(std::declval<SendGoalRequest&>().goal)>::type;
  using Feedback = typename std::remove_reference<
      decltype(std::declval<FeedbackMessage&>().feedback)>::type;
  using Result = typename std::remove_reference<
      decltype(std::declval<GetResultResponse&>().result)>::type;

  enum class ResultCode : int8_t {
    kUnknown = 0,
    kSucceeded = 4,
    kCanceled = 5,
    kAborted = 6,
  };

  struct WrappedResult {
    ResultCode code{ResultCode::kUnknown};
    Result result;
  };

  class GoalHandle {
   private:
    GoalHandle() = default;
    GoalId goal_id_;
    friend class DDSActionEndpoint;
  };
  using GoalHandlePtr = std::shared_ptr<GoalHandle>;

  class ServerGoalContext {
   public:
    bool SetFeedback(const Feedback& feedback) {
      return feedback_handler_ && feedback_handler_(feedback);
    }
    bool Succeed(const Result& result) {
      return SetTerminal(result, ResultCode::kSucceeded);
    }
    bool Abort(const Result& result = Result()) {
      return SetTerminal(result, ResultCode::kAborted);
    }
    bool IsCancelRequested() const {
      return cancel_requested_handler_ &&
             cancel_requested_handler_();
    }

   private:
    using FeedbackHandler = std::function<bool(const Feedback&)>;
    using ResultHandler =
        std::function<bool(const Result&, ResultCode)>;
    using CancelRequestedHandler = std::function<bool()>;

    ServerGoalContext(FeedbackHandler feedback_handler,
                      ResultHandler result_handler,
                      CancelRequestedHandler cancel_requested_handler)
        : feedback_handler_(std::move(feedback_handler)),
          result_handler_(std::move(result_handler)),
          cancel_requested_handler_(
              std::move(cancel_requested_handler)) {}

    bool SetTerminal(const Result& result, ResultCode code) {
      return result_handler_ && result_handler_(result, code);
    }

    FeedbackHandler feedback_handler_;
    ResultHandler result_handler_;
    CancelRequestedHandler cancel_requested_handler_;
    friend class DDSActionEndpoint;
    friend class ServerCancelContext;
  };

  class ServerCancelContext {
   public:
    bool Canceled(const Result& result = Result()) {
      return goal_context_ &&
             goal_context_->SetTerminal(result, ResultCode::kCanceled);
    }

   private:
    explicit ServerCancelContext(
        std::shared_ptr<ServerGoalContext> goal_context)
        : goal_context_(std::move(goal_context)) {}

    std::shared_ptr<ServerGoalContext> goal_context_;
    friend class DDSActionEndpoint;
  };

  using ResultCallback = std::function<void(const WrappedResult&)>;
  using FeedbackCallback = std::function<void(const Feedback&)>;
  using GoalCallback =
      std::function<void(const Goal&, ServerGoalContext&)>;
  using CancelCallback =
      std::function<void(const Goal&, ServerCancelContext&)>;
  using GoalAdmission = std::function<bool(const Goal&)>;
  using CancelAdmission = std::function<bool(const Goal&)>;

  struct ClientOptions {
    DDSScope scope{DDSScope::kTransport};
  };

  struct ServerOptions {
    // Zero removes the limit. The default prevents accidental unbounded
    // creation of long-running Action callback threads.
    std::size_t max_concurrent_goals{8};
    GoalAdmission accept_goal;
    CancelAdmission accept_cancel;
    DDSScope scope{DDSScope::kTransport};
  };

  DDSActionEndpoint(std::string action_name,
                    const ResultCallback& result_handler,
                    const FeedbackCallback& feedback_handler = nullptr,
                    const ClientOptions& options = {});
  DDSActionEndpoint(const GoalCallback& goal_handler,
                    const CancelCallback& cancel_handler,
                    std::string action_name,
                    const ServerOptions& options = {});
  ~DDSActionEndpoint() override;

  DDSActionEndpoint(const DDSActionEndpoint&) = delete;
  DDSActionEndpoint& operator=(const DDSActionEndpoint&) = delete;
  DDSActionEndpoint(DDSActionEndpoint&&) = delete;
  DDSActionEndpoint& operator=(DDSActionEndpoint&&) = delete;

  bool WaitForServer(
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout);
  GoalHandlePtr SendGoal(
      const Goal& goal,
      Vexis::Timeout request_timeout = Vexis::kDefaultServiceTimeout,
      Vexis::Timeout result_timeout = Vexis::kInfiniteTimeout);
  bool CancelGoal(
      const GoalHandlePtr& handle,
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout);
  bool Ok() const noexcept;
  std::string LastError() const;
  void Close() override;
  bool SetCallbackEnabled(bool enabled) override;
  bool IsCallbackEnabled() const noexcept override;

 private:
  using SendGoalService =
      DDSServiceEndpoint<SendGoalRequestType, SendGoalResponseType>;
  using GetResultService =
      DDSServiceEndpoint<GetResultRequestType, GetResultResponseType>;
  using CancelGoalService =
      DDSServiceEndpoint<CancelGoalRequestType, CancelGoalResponseType>;
  using FeedbackPublisher =
      DDSPublisherChannelEndpoint<FeedbackMessageType>;
  using FeedbackSubscriber =
      DDSSubscriberChannelEndpoint<FeedbackMessageType>;
  using StatusPublisher =
      DDSPublisherChannelEndpoint<GoalStatusArrayType>;

  struct ActionLifetimeState {
    std::mutex mutex;
    std::condition_variable cv;
    DDSActionEndpoint* owner{nullptr};
    bool shutdown{false};
    size_t active_operations{0};
    Vexis::detail::CallbackGate callback_gate;
  };

  struct ClientGoalState {
    GoalId goal_id;
    bool pending{true};
  };

  struct ServerGoalState {
    GoalHandlePtr handle;
    Goal goal;
    GoalInfo info;
    Result result;
    int8_t status{1};
    bool cancel_requested{false};
    bool terminal{false};
    Vexis::detail::CallbackGate::Ticket goal_callback_ticket{0};
    Vexis::detail::CallbackGate::Ticket cancel_callback_ticket{0};
    std::shared_ptr<ServerGoalContext> context;
  };

  struct PendingResultRequest {
    GoalId goal_id;
    SampleIdentity request_identity;
  };

  class DeferredGetResultServer {
   public:
    using RequestHandler =
        std::function<void(SampleInfo, const GetResultRequest&)>;

    DeferredGetResultServer(
        const RequestHandler& handler,
        const std::string& service_name,
        DDSScope scope);
    ~DeferredGetResultServer();

    void Respond(const SampleIdentity& request_identity,
                 const GetResultResponse& response);
    bool Ok() const noexcept {
      return request_subscriber_ && request_subscriber_->Ok() &&
             response_publisher_ && response_publisher_->Ok();
    }

   private:
    std::shared_ptr<Vexis::detail::DDSPublisher<GetResultResponseType>>
        response_publisher_;
    std::unique_ptr<Vexis::detail::DDSSubscriber<GetResultRequestType>>
        request_subscriber_;
  };

  class AsyncOperationGuard {
   public:
    explicit AsyncOperationGuard(
        std::shared_ptr<ActionLifetimeState> state);
    ~AsyncOperationGuard();

    DDSActionEndpoint* Owner() const { return owner_; }
    explicit operator bool() const { return owner_ != nullptr; }

   private:
    std::shared_ptr<ActionLifetimeState> state_;
    DDSActionEndpoint* owner_{nullptr};
  };

  static constexpr bool SupportsScope(DDSScope scope) noexcept {
    return scope == DDSScope::kLocal || scope == DDSScope::kLan ||
           scope == DDSScope::kNet || scope == DDSScope::kTransport;
  }

  static std::string NormalizeActionName(const std::string& action_name);
  static GoalId GenerateGoalId();
  static bool SameGoalId(const GoalId& lhs, const GoalId& rhs);
  static bool IsZeroGoalId(const GoalId& goal_id);
  static bool IsTerminalStatus(int8_t status);
  static ResultCode ToResultCode(int8_t status);
  static DDSActionEndpoint* AcquireAsyncOwner(
      const std::shared_ptr<ActionLifetimeState>& state);
  static void ReleaseAsyncOwner(
      const std::shared_ptr<ActionLifetimeState>& state);
  void RegisterClientGoal(const GoalId& goal_id);
  void ResolveClientGoal(const GoalId& goal_id, bool accepted);
  bool IsClientGoal(const GoalId& goal_id);
  void HandleFeedback(const FeedbackMessage& feedback);
  void StartResultWaiter(const GoalHandlePtr& handle,
                         Vexis::Timeout result_timeout);
  void HandleGoalRequest(
      const SendGoalRequest& request, SendGoalResponse& response);
  void StartGoal(const SendGoalRequest& request,
                 const SendGoalResponse& response,
                 bool response_sent);
  void HandleResultRequest(
      SampleInfo info, const GetResultRequest& request);
  void HandleCancelRequest(
      const CancelGoalRequest& request, CancelGoalResponse& response);
  void StartCancel(const CancelGoalRequest& request,
                   const CancelGoalResponse& response,
                   bool response_sent);
  std::shared_ptr<ServerGoalState> FindServerGoalLocked(
      const GoalId& goal_id);
  std::shared_ptr<ServerGoalState> FindServerGoal(
      const GoalId& goal_id);
  bool PublishServerFeedback(
      const GoalId& goal_id, const Feedback& feedback);
  bool FinishServerGoal(
      const GoalId& goal_id, const Result& result, ResultCode code);
  bool IsCancelRequested(const GoalId& goal_id);
  bool WriteStatus(const GoalId& goal_id, int8_t status);
  bool WriteFeedback(const GoalId& goal_id, const Feedback& feedback);
  void SetError(std::string error) const;

  inline static thread_local const void* s_callback_state_{nullptr};
  struct ActiveCallbackGuard {
    explicit ActiveCallbackGuard(const void* state)
        : prev(s_callback_state_) {
      s_callback_state_ = state;
    }
    ~ActiveCallbackGuard() { s_callback_state_ = prev; }
    const void* prev;
  };

  std::unique_ptr<SendGoalService> send_goal_client_;
  std::unique_ptr<SendGoalService> send_goal_server_;
  std::unique_ptr<GetResultService> get_result_client_;
  std::unique_ptr<DeferredGetResultServer> get_result_server_;
  std::unique_ptr<CancelGoalService> cancel_goal_client_;
  std::unique_ptr<CancelGoalService> cancel_goal_server_;
  std::unique_ptr<FeedbackPublisher> feedback_publisher_;
  std::unique_ptr<FeedbackSubscriber> feedback_subscriber_;
  std::unique_ptr<StatusPublisher> status_publisher_;

  ResultCallback result_handler_{nullptr};
  FeedbackCallback feedback_handler_{nullptr};
  GoalCallback goal_handler_{nullptr};
  CancelCallback cancel_handler_{nullptr};
  ServerOptions server_options_;
  std::shared_ptr<ActionLifetimeState> lifetime_state_{
      std::make_shared<ActionLifetimeState>()};
  std::mutex client_goals_mutex_;
  std::vector<ClientGoalState> client_goals_;
  std::mutex server_goals_mutex_;
  std::vector<std::shared_ptr<ServerGoalState>> server_goals_;
  std::vector<PendingResultRequest> pending_result_requests_;
  mutable std::mutex error_mutex_;
  mutable std::string last_error_;
  std::once_flag close_once_;
};

}  // namespace detail
}  // namespace Vexis

template<typename SendGoalRequestType,
         typename SendGoalResponseType,
         typename GetResultRequestType,
         typename GetResultResponseType,
         typename CancelGoalRequestType,
         typename CancelGoalResponseType,
         typename FeedbackMessageType,
         typename GoalStatusArrayType>
struct DDSAction {
 private:
  DDSAction() = delete;
  using Endpoint = Vexis::detail::DDSActionEndpoint<
      SendGoalRequestType,
      SendGoalResponseType,
      GetResultRequestType,
      GetResultResponseType,
      CancelGoalRequestType,
      CancelGoalResponseType,
      FeedbackMessageType,
      GoalStatusArrayType>;

 public:
  using Goal = typename Endpoint::Goal;
  using Feedback = typename Endpoint::Feedback;
  using Result = typename Endpoint::Result;
  using ResultCode = typename Endpoint::ResultCode;
  using WrappedResult = typename Endpoint::WrappedResult;
  using GoalHandle = typename Endpoint::GoalHandle;
  using GoalHandlePtr = typename Endpoint::GoalHandlePtr;
  using ServerGoalContext = typename Endpoint::ServerGoalContext;
  using ServerCancelContext = typename Endpoint::ServerCancelContext;
  using ResultCallback = typename Endpoint::ResultCallback;
  using FeedbackCallback = typename Endpoint::FeedbackCallback;
  using GoalCallback = typename Endpoint::GoalCallback;
  using CancelCallback = typename Endpoint::CancelCallback;
  using GoalAdmission = typename Endpoint::GoalAdmission;
  using CancelAdmission = typename Endpoint::CancelAdmission;
  using ClientOptions = typename Endpoint::ClientOptions;
  using ServerOptions = typename Endpoint::ServerOptions;

  class Client final : private Endpoint {
   public:
    Client(std::string action_name,
           const ResultCallback& result_handler,
           const FeedbackCallback& feedback_handler = nullptr,
           const ClientOptions& options = {})
        : Endpoint(std::move(action_name),
                   result_handler,
                   feedback_handler,
                   options) {}

    using Endpoint::CancelGoal;
    using Endpoint::Close;
    using Endpoint::IsCallbackEnabled;
    using Endpoint::LastError;
    using Endpoint::Ok;
    using Endpoint::SendGoal;
    using Endpoint::SetCallbackEnabled;
    using Endpoint::WaitForServer;
  };

  class Server final : private Endpoint {
   public:
    Server(const GoalCallback& goal_handler,
           const CancelCallback& cancel_handler,
           std::string action_name,
           const ServerOptions& options = {})
        : Endpoint(goal_handler,
                   cancel_handler,
                   std::move(action_name),
                   options) {}

    using Endpoint::Close;
    using Endpoint::IsCallbackEnabled;
    using Endpoint::LastError;
    using Endpoint::Ok;
    using Endpoint::SetCallbackEnabled;
  };
};

#include "vexis/detail/dds/dds_action_channel.hpp"


namespace Vexis {
using ::DDSAction;
}  // namespace Vexis

#endif  // VEXIS_CHANNEL_DDS_ACTION_H_

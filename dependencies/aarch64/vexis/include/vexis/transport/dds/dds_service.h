#ifndef VEXIS_CHANNEL_DDS_SERVICE_H_
#define VEXIS_CHANNEL_DDS_SERVICE_H_

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "vexis/base/timeout.h"
#include "vexis/transport/dds/dds_channel.h"
#include "vexis/detail/timer_scheduler.h"

namespace Vexis {
namespace detail {

template<typename RequestType, typename ResponseType>
class DDSServiceEndpoint : public Common::CallbackEndpointBase {
  using ReqType = typename RequestType::type;
  using ResType = typename ResponseType::type;
  using Callback = std::function<void(const ReqType&, ResType&)>;
  using ResponseSentCallback =
      std::function<void(const ReqType&, const ResType&, bool)>;

 public:
  struct ClientOptions {
    DDSScope scope{DDSScope::kTransport};
  };

  struct ServerOptions {
    Vexis::TaskQoS callback_qos{Vexis::TaskQoS::kNone};
    DDSScope scope{DDSScope::kTransport};
  };

  DDSServiceEndpoint(std::string service_name,
                     const ClientOptions& options = {});
  DDSServiceEndpoint(
      Callback handler,
      std::string service_name,
      const ServerOptions& options = {});
  ~DDSServiceEndpoint() override;
  DDSServiceEndpoint(const DDSServiceEndpoint&) = delete;
  DDSServiceEndpoint& operator=(const DDSServiceEndpoint&) = delete;
  DDSServiceEndpoint(DDSServiceEndpoint&&) = delete;
  DDSServiceEndpoint& operator=(DDSServiceEndpoint&&) = delete;

  bool WaitForServer(
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout);
  std::shared_ptr<ResType> Call(
      const ReqType& req,
      Vexis::Timeout timeout = Vexis::kDefaultServiceTimeout);
  bool Ok() const noexcept;
  std::string LastError() const;
  void Close() override;
  bool SetCallbackEnabled(bool enabled) override;
  bool IsCallbackEnabled() const noexcept override;

 protected:
  // Lifecycle hook for internal composite channels. It permanently rejects
  // new calls, wakes pending calls and discovery waits, then drains both.
  void ShutdownPendingCalls();

 private:
  static constexpr bool SupportsScope(DDSScope scope) noexcept {
    return scope == DDSScope::kLocal || scope == DDSScope::kLan ||
           scope == DDSScope::kNet || scope == DDSScope::kTransport;
  }

  DDSServiceEndpoint(Callback handler,
                     ResponseSentCallback response_sent_handler,
                     std::string service_name,
                     const ServerOptions& options = {});

  template<typename, typename, typename, typename,
           typename, typename, typename, typename>
  friend class DDSActionEndpoint;

  std::unique_ptr<Vexis::detail::DDSPublisher<RequestType>>
      request_publisher_;
  std::unique_ptr<Vexis::detail::DDSSubscriber<RequestType>>
      request_subscriber_;
  std::shared_ptr<Vexis::detail::DDSPublisher<ResponseType>>
      response_publisher_;
  std::unique_ptr<Vexis::detail::DDSSubscriber<ResponseType>>
      response_subscriber_;

  void RequestCall(eprosima::fastdds::dds::SampleInfo info, const ReqType& data);
  void ResponseCall(eprosima::fastdds::dds::SampleInfo info, const ResType& data);

  Callback handler_{nullptr};
  ResponseSentCallback response_sent_handler_{nullptr};

  struct CallContext {
    std::mutex mtx;
    std::condition_variable cv;
    ResType result{};
    std::function<void(std::shared_ptr<ResType>)> async_callback;
    std::atomic<Vexis::detail::ScheduledTaskId> timeout_task{
        Vexis::detail::kInvalidScheduledTaskId};
    bool is_available{false};
    bool cancelled{false};
    bool asynchronous{false};
  };

  struct ClientCallState {
    ClientCallState() { pending_calls.reserve(16); }
    std::mutex mutex;
    eprosima::fastdds::rtps::GUID_t request_writer_guid;
    eprosima::fastdds::rtps::GUID_t response_reader_guid;
    std::vector<std::pair<eprosima::fastdds::rtps::SampleIdentity,
                          std::shared_ptr<CallContext>>> pending_calls;
    std::vector<std::pair<eprosima::fastdds::rtps::SampleIdentity,
                          std::shared_ptr<ResType>>> early_responses;
    size_t writes_in_progress{0};
    std::atomic<bool> shutting_down{false};
    bool calls_drained{false};  // Protected by call_lifecycle_mutex_.
  };

  static constexpr uint64_t kCallShuttingDown = 1ULL;
  static constexpr uint64_t kActiveCallUnit = 2ULL;

  struct CallGuard {
    explicit CallGuard(DDSServiceEndpoint* service)
        : endpoint(service->BeginCall() ? service : nullptr) {}
    CallGuard(const CallGuard&) = delete;
    ~CallGuard() { if (endpoint) endpoint->EndCall(); }
    explicit operator bool() const { return endpoint != nullptr; }
    DDSServiceEndpoint* const endpoint;
  };

  bool IsServerMatched() const;
  bool BeginCall() noexcept;
  void EndCall() noexcept;
  static void CancelTimeoutTask(CallContext& ctx) noexcept;
  bool SendRequest(
      const ReqType& req,
      const std::shared_ptr<CallContext>& ctx,
      eprosima::fastdds::rtps::SampleIdentity* out_identity,
      bool* out_completed_early);
  bool CallAsync(
      const ReqType& req,
      Vexis::Timeout timeout,
      std::function<void(std::shared_ptr<ResType>)> callback);
  void SetError(std::string error) const;

  std::shared_ptr<ClientCallState> client_call_state_{
      std::make_shared<ClientCallState>()};
  std::atomic<uint64_t> call_state_{0};
  std::mutex call_lifecycle_mutex_;
  std::condition_variable call_lifecycle_cv_;
  mutable std::mutex error_mutex_;
  mutable std::string last_error_;
  mutable std::atomic<bool> has_error_{false};
  std::once_flag close_once_;
};

}  // namespace detail
}  // namespace Vexis

template<typename RequestType, typename ResponseType>
struct DDSService {
 private:
  DDSService() = delete;
  using Endpoint =
      Vexis::detail::DDSServiceEndpoint<RequestType, ResponseType>;

 public:
  using ReqType = typename RequestType::type;
  using ResType = typename ResponseType::type;
  using Callback = std::function<void(const ReqType&, ResType&)>;
  using ClientOptions = typename Endpoint::ClientOptions;
  using ServerOptions = typename Endpoint::ServerOptions;

  class Client final : private Endpoint {
   public:
    explicit Client(std::string service_name,
                    const ClientOptions& options = {})
        : Endpoint(std::move(service_name), options) {}

    using Endpoint::Call;
    using Endpoint::Close;
    using Endpoint::LastError;
    using Endpoint::Ok;
    using Endpoint::WaitForServer;
  };

  class Server final : private Endpoint {
   public:
    Server(Callback handler,
           std::string service_name,
           const ServerOptions& options = {})
        : Endpoint(std::move(handler), std::move(service_name), options) {}

    using Endpoint::Close;
    using Endpoint::IsCallbackEnabled;
    using Endpoint::LastError;
    using Endpoint::Ok;
    using Endpoint::SetCallbackEnabled;
  };
};

#include "vexis/detail/dds/dds_service_channel.hpp"


namespace Vexis {
using ::DDSService;
}  // namespace Vexis

#endif  // VEXIS_CHANNEL_DDS_SERVICE_H_

#ifndef VEXIS_CHANNEL_DDS_CHANNEL_H_
#define VEXIS_CHANNEL_DDS_CHANNEL_H_

#include <fastdds/dds/domain/DomainParticipant.hpp>
#include <fastdds/dds/publisher/DataWriter.hpp>
#include <fastdds/dds/publisher/Publisher.hpp>
#include <fastdds/dds/publisher/PublisherListener.hpp>
#include <fastdds/dds/publisher/qos/PublisherQos.hpp>
#include <fastdds/dds/publisher/qos/WriterQos.hpp>
#include <fastdds/dds/subscriber/DataReader.hpp>
#include <fastdds/dds/subscriber/Subscriber.hpp>
#include <fastdds/dds/subscriber/SubscriberListener.hpp>
#include <fastdds/dds/subscriber/qos/SubscriberQos.hpp>
#include <fastdds/dds/topic/Topic.hpp>
#include <fastdds/dds/topic/TypeSupport.hpp>
#include <fastcdr/Cdr.h>
#include <fastcdr/CdrSizeCalculator.hpp>
#include <fastcdr/FastBuffer.h>
#include <pthread.h>

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "vexis/base/channel_base.h"
#include "vexis/base/task_qos.h"
#include "vexis/base/typed_message_cache.h"
#include "vexis/transport/dds/dds_manager.h"
#include "vexis/detail/callback_gate.h"
#include "vexis/detail/channel_endpoint.hpp"
#include "vexis/detail/dds/dds_qos.h"
#include "vexis/detail/dds/dds_reply_matches.h"
#include "vexis/detail/rate_tracker.h"
#include "vexis/detail/serial_callback_runtime.h"

struct DDSPublisherOptions {
  DDSScope scope{DDSScope::kTransport};
  ChannelMode mode{ChannelMode::kDefault};
};

struct DDSSubscriberOptions {
  DDSScope scope{DDSScope::kTransport};
  ChannelMode mode{ChannelMode::kDefault};
  Vexis::TaskQoS callback_qos{Vexis::TaskQoS::kNone};
  std::string content_filter;
};

namespace Vexis {
namespace detail {

template<>
struct ChannelOptionsCodec<DDSPublisherOptions> {
  static constexpr int32_t Style(
      const DDSPublisherOptions& options) noexcept {
    return PackChannelStyle(options.scope, options.mode);
  }

  static constexpr DDSPublisherOptions FromStyle(int32_t style) noexcept {
    return {DDSScopeFromStyle(style), ChannelModeFromStyle(style)};
  }
};

template<>
struct ChannelOptionsCodec<DDSSubscriberOptions> {
  static constexpr int32_t Style(
      const DDSSubscriberOptions& options) noexcept {
    return PackChannelStyle(options.scope, options.mode);
  }

  static DDSSubscriberOptions FromStyle(
      int32_t style,
      Vexis::TaskQoS callback_qos = Vexis::TaskQoS::kNone,
      std::string content_filter = {}) {
    return {DDSScopeFromStyle(style),
            ChannelModeFromStyle(style),
            callback_qos,
            std::move(content_filter)};
  }
};

template<typename PubSubType>
class DDSMessage {
public:
  DDSMessage(std::string name,
             std::string topic_prefix,
             std::string filter_say,
             eprosima::fastdds::dds::DomainParticipant* participant);
  ~DDSMessage();
  std::string GetMessageName(std::string type_name);
  std::string name_;
  eprosima::fastdds::dds::Topic* topic_{nullptr};
  eprosima::fastdds::dds::ContentFilteredTopic* content_filtered_topic_{nullptr};
  eprosima::fastdds::dds::TypeSupport type_{nullptr};
private:
  eprosima::fastdds::dds::DomainParticipant* participant_ {nullptr};
};

template<typename PubSubType>
class DDSPublisher {
  using Type = typename PubSubType::type;
public:
  DDSPublisher(std::string topic_name, int32_t style, std::string topic_prefix);
  ~DDSPublisher();

  void DefaultQos(eprosima::fastdds::dds::DataWriterQos& qos, std::string topic_name, int32_t style, std::string topic_prefix);

  bool Write(const Type* data);
  bool WriteWithParam(const Type* data, eprosima::fastdds::rtps::WriteParams& param);

  Type* LoanSample();
  bool DiscardLoan(Type* data);
  void* CreateSample();
  void DeleteSample(void* data);

  float GetRate();
  int GetMatchedCount();
  std::vector<eprosima::fastdds::rtps::GUID_t> GetMatchedGuids() const;
  eprosima::fastdds::rtps::GUID_t GetGuid() const noexcept {
    return writer_ ? writer_->guid() : eprosima::fastdds::rtps::GUID_t{};
  }
  const std::shared_ptr<DDSReplyMatches>& ReplyMatches() const noexcept {
    return listener_.reply_matches_;
  }
  std::string GetTypeName() const;
  Common::Time GetPublishTime();
  bool Ok() const noexcept { return writer_ != nullptr; }

private:
  int32_t style_;
  bool participant_acquired_{false};
  eprosima::fastdds::dds::DomainParticipant* participant_ {nullptr};
  eprosima::fastdds::dds::Publisher* publisher_ {nullptr};
  eprosima::fastdds::dds::DataWriter* writer_ {nullptr};

  class PubListener : public eprosima::fastdds::dds::DataWriterListener {
  public:
    PubListener();
    ~PubListener() override { }
    void on_publication_matched(
      eprosima::fastdds::dds::DataWriter* writer,
      const eprosima::fastdds::dds::PublicationMatchedStatus& info) override;

    std::atomic_int matched_ {0};
    std::shared_ptr<DDSReplyMatches> reply_matches_;

    std::atomic<uint32_t> msg_count_{0};
    Vexis::detail::RateTracker rate_;

    std::atomic<int64_t> publish_time_nsec_{0};
  } listener_;

  std::unique_ptr<DDSMessage<PubSubType>> message_;
};

template<typename PubSubType>
class DDSSubscriber {
  using Type = typename PubSubType::type;
  using Callback = std::function<void(const Type&)>;
  using CallbackWithSample = std::function<void(eprosima::fastdds::dds::SampleInfo, const Type&)>;
public:
  DDSSubscriber(Callback handler,
                std::string topic_name,
                int32_t style,
                std::string topic_prefix,
                std::string filter_say,
                Vexis::TaskQoS callback_qos = Vexis::TaskQoS::kNone);
  DDSSubscriber(CallbackWithSample handler,
                std::string topic_name,
                int32_t style,
                std::string topic_prefix,
                std::string filter_say,
                Vexis::TaskQoS callback_qos = Vexis::TaskQoS::kNone);
  ~DDSSubscriber();

  void DefaultQos(eprosima::fastdds::dds::DataReaderQos& qos, std::string topic_name, int32_t style, std::string topic_prefix);

  float GetRate();
  int GetMatchedCount();
  std::vector<eprosima::fastdds::rtps::GUID_t> GetMatchedGuids() const;
  eprosima::fastdds::rtps::GUID_t GetGuid() const noexcept {
    return reader_ ? reader_->guid() : eprosima::fastdds::rtps::GUID_t{};
  }
  bool IsUpdate(uint16_t msec);
  std::string GetTypeName() const;
  Common::Time GetPublishTime();
  bool Ok() const noexcept { return reader_ != nullptr; }
  bool SetCallbackEnabled(bool enabled) noexcept {
    return listener_.callback_gate_.SetEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return listener_.callback_gate_.IsEnabled();
  }
  bool IsCurrentCallbackThread() const noexcept {
    return listener_.IsCurrentCallbackThread();
  }

  void EnableCache(int capacity);
  void ClearCache();
  std::deque<std::shared_ptr<Type>> GetCache(std::size_t num = 0);
  std::unique_ptr<Vexis::TypedMessageCache<std::shared_ptr<Type>>> cache_pool_;

private:
  void Init(std::string topic_name,
            int32_t style,
            std::string topic_prefix,
            std::string filter_say,
            Vexis::TaskQoS callback_qos);

  int32_t style_{0};
  std::mutex cache_init_mutex_;
  bool participant_acquired_{false};
  eprosima::fastdds::dds::DomainParticipant* participant_ {nullptr};
  eprosima::fastdds::dds::Subscriber* subscriber_ {nullptr};
  eprosima::fastdds::dds::DataReader* reader_ {nullptr};
  std::string topic_name_;

  class SubListener : public eprosima::fastdds::dds::DataReaderListener,
                      public Vexis::detail::SerialCallbackEndpoint {
  public:
    SubListener();
    ~SubListener() override { }
    bool DispatchAvailable() override;
    void on_data_available(
        eprosima::fastdds::dds::DataReader* reader) override;
    void on_subscription_matched(eprosima::fastdds::dds::DataReader* reader, const eprosima::fastdds::dds::SubscriptionMatchedStatus& info) override;
    bool IsCurrentCallbackThread() const noexcept {
      return s_active_callback_ == this ||
          Vexis::detail::SerialCallbackRuntime::IsCurrent(
              receiver_registration_);
    }

    void Doing(eprosima::fastdds::dds::SampleInfo info,
               void* data,
               Vexis::detail::CallbackGate::Ticket callback_ticket);
    void ProcessData(
        const eprosima::fastdds::dds::SampleInfo& info,
        void* data,
        Vexis::detail::CallbackGate::Ticket callback_ticket);
    void InvokeHandlers(const eprosima::fastdds::dds::SampleInfo& info,
                        const Type& data,
                        Vexis::detail::CallbackGate::Ticket
                            callback_ticket) noexcept;
    void HandleZeroCopySample(
        const eprosima::fastdds::dds::SampleInfo& info,
        const Type& data,
        Vexis::detail::CallbackGate::Ticket callback_ticket);
    void BeginCallback();
    void FinishCallback();
    void FinishDoing();
    void NotifyShutdownIfIdle();
    void* AcquireSample();
    void ReleaseSample(void* data);
    void DeleteSample(void* data);
    void ClearSamplePool();

    void SetCache(Vexis::TypedMessageCache<std::shared_ptr<Type>>* pool,
                  const std::string& topic_name);

    Callback handler_;
    CallbackWithSample handler_with_sample_;
    eprosima::fastdds::dds::TypeSupport type_;
    int32_t style_{0};
    alignas(64) std::atomic_bool is_shutdown_{false};
    std::atomic_int doing_num_{0};
    std::atomic_int callback_active_{0};
    std::atomic_int matched_ {0};
    size_t idle_sample_bytes_{0};  // Protected by sample_pool_mutex_.

    alignas(64) std::atomic<uint32_t> msg_count_{0};
    Vexis::detail::RateTracker rate_;
    std::atomic<int64_t> publish_time_nsec_{0};

    std::atomic<Vexis::TypedMessageCache<std::shared_ptr<Type>>*>
        cache_pool_{nullptr};
    std::string cache_topic_name_;
    Vexis::TaskQoS callback_qos_{Vexis::TaskQoS::kNone};

    std::mutex shutdown_mutex_;
    std::condition_variable shutdown_cv_;

    static constexpr size_t kSamplePoolMaxSize = 64;
    static constexpr size_t kSamplePoolMaxBytes = 8ULL * 1024 * 1024;
    static constexpr size_t kZeroCopyCacheCopyLimitBytes = 1024ULL * 1024ULL;
    std::mutex sample_pool_mutex_;
    std::vector<void*> sample_pool_;
    void* serial_sample_{nullptr};
    std::atomic_bool zero_copy_cache_warned_{false};
    Vexis::detail::CallbackGate callback_gate_;
    eprosima::fastdds::dds::DataReader* reader_{nullptr};
    Vexis::detail::SerialCallbackRuntime::Handle receiver_registration_;
    inline static thread_local const SubListener* s_active_callback_{nullptr};
  } listener_;

  std::unique_ptr<DDSMessage<PubSubType>> message_;
};

template<typename PubSubType>
class DDSPublisherChannelEndpoint
    : public ChannelEndpoint<
          DDSPublisher<PubSubType>,
          typename PubSubType::type,
          Common::ChannelBase,
          Common::ChannelTransport::kDDS,
          Common::ChannelRole::kPublisher> {
  using Backend = DDSPublisher<PubSubType>;
  using Base = ChannelEndpoint<Backend,
                               typename PubSubType::type,
                               Common::ChannelBase,
                               Common::ChannelTransport::kDDS,
                               Common::ChannelRole::kPublisher>;

 public:
  using Type = typename PubSubType::type;

  DDSPublisherChannelEndpoint(
      std::string topic_name = "default",
      const DDSPublisherOptions& options = {});
  DDSPublisherChannelEndpoint(const DDSPublisherChannelEndpoint&) = delete;
  DDSPublisherChannelEndpoint& operator=(
      const DDSPublisherChannelEndpoint&) = delete;
  DDSPublisherChannelEndpoint(DDSPublisherChannelEndpoint&&) = delete;
  DDSPublisherChannelEndpoint& operator=(
      DDSPublisherChannelEndpoint&&) = delete;

  class LoanedSample {
   public:
    LoanedSample() = default;
    ~LoanedSample() { Reset(); }
    LoanedSample(const LoanedSample&) = delete;
    LoanedSample& operator=(const LoanedSample&) = delete;
    LoanedSample(LoanedSample&& other) noexcept
        : sample_(std::exchange(other.sample_, nullptr)),
          backend_(std::move(other.backend_)),
          active_(std::move(other.active_)) {}
    LoanedSample& operator=(LoanedSample&& other) noexcept {
      if (this != &other) {
        Reset();
        sample_ = std::exchange(other.sample_, nullptr);
        backend_ = std::move(other.backend_);
        active_ = std::move(other.active_);
      }
      return *this;
    }

    explicit operator bool() const noexcept { return sample_ != nullptr; }
    Type& Get() { return *sample_; }
    const Type& Get() const { return *sample_; }
    Type* operator->() { return sample_; }
    const Type* operator->() const { return sample_; }
    void Reset() {
      if (backend_ && sample_) backend_->DiscardLoan(sample_);
      if (active_) active_->store(false, std::memory_order_release);
      sample_ = nullptr;
      backend_ = {};
      active_.reset();
    }

   private:
    LoanedSample(Type* sample,
                 typename Base::BackendAccess backend,
                 std::shared_ptr<std::atomic_bool> active)
        : sample_(sample),
          backend_(std::move(backend)),
          active_(std::move(active)) {}

    Type* sample_{nullptr};
    typename Base::BackendAccess backend_;
    std::shared_ptr<std::atomic_bool> active_;
    friend class DDSPublisherChannelEndpoint;
  };

  [[nodiscard]] LoanedSample Loan() {
    bool expected = false;
    if (!loan_active_->compare_exchange_strong(
            expected, true, std::memory_order_acq_rel)) {
      return {};
    }
    auto publisher = this->AcquireBackend();
    if (!publisher) {
      loan_active_->store(false, std::memory_order_release);
      return {};
    }
    auto* sample = publisher->LoanSample();
    if (!sample) {
      loan_active_->store(false, std::memory_order_release);
      return {};
    }
    return LoanedSample(sample, std::move(publisher), loan_active_);
  }

  bool Write(LoanedSample&& loan) {
    if (this->IsClosing() || loan.active_.get() != loan_active_.get() ||
        !loan.backend_ || !loan.sample_) {
      loan.Reset();
      return false;
    }
    if (!loan.backend_->Write(loan.sample_)) {
      loan.Reset();
      return false;
    }
    loan_active_->store(false, std::memory_order_release);
    loan.sample_ = nullptr;
    loan.backend_ = {};
    loan.active_.reset();
    return true;
  }

  template<typename T>
  bool WriteZeroCopy(const T& data) {
    auto loan = Loan();
    if (!loan) return false;
    try {
      eprosima::fastcdr::FastBuffer buffer(
          const_cast<char*>(loan->message.data()), loan->message.size());
      eprosima::fastcdr::Cdr cdr(buffer);
      serialize(cdr, data);
      return Write(std::move(loan));
    } catch (...) {
      return false;
    }
  }

  bool Write(const Type& data);

 private:
  std::shared_ptr<std::atomic_bool> loan_active_{
      std::make_shared<std::atomic_bool>(false)};
};

template<typename PubSubType>
class DDSSubscriberChannelEndpoint
    : public SubscriberChannelEndpoint<
          DDSSubscriber<PubSubType>,
          typename PubSubType::type,
          Common::ChannelTransport::kDDS> {
  using Base = SubscriberChannelEndpoint<
      DDSSubscriber<PubSubType>,
      typename PubSubType::type,
      Common::ChannelTransport::kDDS>;

 public:
  using Type = typename PubSubType::type;
  using Callback = std::function<void(const Type&)>;

  DDSSubscriberChannelEndpoint(
      Callback handler,
      std::string topic_name = "default",
      const DDSSubscriberOptions& options = {});
  DDSSubscriberChannelEndpoint(const DDSSubscriberChannelEndpoint&) = delete;
  DDSSubscriberChannelEndpoint& operator=(
      const DDSSubscriberChannelEndpoint&) = delete;
  DDSSubscriberChannelEndpoint(DDSSubscriberChannelEndpoint&&) = delete;
  DDSSubscriberChannelEndpoint& operator=(
      DDSSubscriberChannelEndpoint&&) = delete;

};

}  // namespace detail
}  // namespace Vexis

template<typename PubSubType>
struct DDSChannel {
 private:
  DDSChannel() = delete;

 public:
  using Type = typename PubSubType::type;
  using PubSubTypeT = PubSubType;
  using Callback = std::function<void(const Type&)>;
  using PublisherOptions = DDSPublisherOptions;
  using SubscriberOptions = DDSSubscriberOptions;

  template<typename T>
  static std::optional<T> DecodeZeroCopy(const Type& sample) {
    try {
      T data;
      eprosima::fastcdr::FastBuffer buffer(
          const_cast<char*>(sample.message.data()),
          sample.message.size());
      eprosima::fastcdr::Cdr cdr(buffer);
      deserialize(cdr, data);
      return data;
    } catch (...) {
      return std::nullopt;
    }
  }

  using Publisher =
      Vexis::detail::DDSPublisherChannelEndpoint<PubSubType>;
  using Subscriber =
      Vexis::detail::DDSSubscriberChannelEndpoint<PubSubType>;
};

#include "vexis/detail/dds/dds_message.hpp"
#include "vexis/detail/dds/dds_publisher.hpp"
#include "vexis/detail/dds/dds_subscriber.hpp"
#include "vexis/detail/dds/dds_channel.hpp"


namespace Vexis {
using ::DDSPublisherOptions;
using ::DDSSubscriberOptions;
using ::DDSChannel;
}  // namespace Vexis

#endif  // VEXIS_CHANNEL_DDS_CHANNEL_H_

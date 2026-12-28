#ifndef VEXIS_CHANNEL_SHM_CHANNEL_H_
#define VEXIS_CHANNEL_SHM_CHANNEL_H_

#include "vexis/base/typed_message_cache.h"
#include "vexis/base/pthread_pool.h"
#include "vexis/transport/shm/shm_types.h"
#include "vexis/transport/shm/shm_manager.h"
#include "vexis/detail/callback_gate.h"
#include "vexis/detail/channel_endpoint.hpp"
#include "vexis/detail/rate_tracker.h"
#include "vexis/detail/serial_callback_runtime.h"
#include "vexis/detail/shm/shm_ring.h"
#include "vexis/detail/shm/shm_topic_registry.h"

#include <atomic>
#include <cstddef>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

struct SHMPublisherOptions {
  ChannelMode mode{ChannelMode::kSensorHighFreq};
  uint32_t capacity{0};
};

struct SHMSubscriberOptions {
  ChannelMode mode{ChannelMode::kSensorHighFreq};
  Vexis::TaskQoS callback_qos{Vexis::TaskQoS::kNone};
  uint32_t capacity{0};
};

namespace Vexis {

namespace detail {

template<>
struct ChannelOptionsCodec<SHMPublisherOptions> {
  static constexpr int32_t Style(
      const SHMPublisherOptions& options) noexcept {
    return PackChannelStyle(DDSScope::kLocal, options.mode);
  }

  static constexpr SHMPublisherOptions FromStyle(
      int32_t style, uint32_t capacity = 0) noexcept {
    return {ChannelModeFromStyle(style), capacity};
  }
};

template<>
struct ChannelOptionsCodec<SHMSubscriberOptions> {
  static constexpr int32_t Style(
      const SHMSubscriberOptions& options) noexcept {
    return PackChannelStyle(DDSScope::kLocal, options.mode);
  }

  static constexpr SHMSubscriberOptions FromStyle(
      int32_t style,
      Vexis::TaskQoS callback_qos = Vexis::TaskQoS::kNone,
      uint32_t capacity = 0) noexcept {
    return {ChannelModeFromStyle(style), callback_qos, capacity};
  }
};

}  // namespace detail

struct SHMChannelProfile {
  uint32_t capacity{64};
  uint32_t write_wait_timeout_us{1000};
  uint32_t max_borrowed_samples_per_process{0};
  uint32_t adaptive_spin_iterations{256};
  bool pretouch_mapping{true};
  SHMOverflowPolicy overflow_policy{SHMOverflowPolicy::kDropNew};
};

inline uint64_t ShmFnv1a64(const char* text) {
  uint64_t hash = 1469598103934665603ULL;
  if (!text) {
    return hash;
  }
  while (*text) {
    hash ^= static_cast<uint8_t>(*text++);
    hash *= 1099511628211ULL;
  }
  return hash;
}

template<typename MsgType>
struct SHMTypeTraits {
  static uint64_t TypeHash() {
    uint64_t hash = ShmFnv1a64(typeid(MsgType).name());
    hash ^= static_cast<uint64_t>(sizeof(MsgType)) + 0x9e3779b97f4a7c15ULL +
            (hash << 6) + (hash >> 2);
    hash ^= static_cast<uint64_t>(alignof(MsgType)) + 0x9e3779b97f4a7c15ULL +
            (hash << 6) + (hash >> 2);
    return hash;
  }

  static constexpr uint32_t MaxBorrowedSamplesPerProcess() {
    return 0;
  }
};

inline int32_t ShmModeFromStyle(int32_t style) {
  return style & 0xF00;
}

inline bool ShmIsHeavyPayload(size_t payload_size) {
  return payload_size >= 1024U * 1024U;
}

inline SHMChannelProfile ShmProfileFromStyle(int32_t style,
                                             size_t payload_size,
                                             uint32_t requested_capacity,
                                             uint32_t requested_max_borrowed) {
  SHMChannelProfile profile;
  const int32_t mode = ShmModeFromStyle(style);
  const bool heavy_payload = ShmIsHeavyPayload(payload_size) ||
      mode == static_cast<int32_t>(ChannelMode::kSensorHeavy);

  if (heavy_payload) {
    profile.capacity = 4;
    profile.write_wait_timeout_us = 0;
    profile.max_borrowed_samples_per_process = 1;
    profile.adaptive_spin_iterations = 0;
    profile.pretouch_mapping = false;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  } else if (mode == static_cast<int32_t>(ChannelMode::kSensorHighFreq) ||
             mode == static_cast<int32_t>(ChannelMode::kCmdHighFreq) ||
             mode == static_cast<int32_t>(ChannelMode::kTF)) {
    profile.capacity = 64;
    profile.write_wait_timeout_us = 1000;
    profile.max_borrowed_samples_per_process = 2;
    profile.adaptive_spin_iterations = 1024;
    profile.pretouch_mapping = true;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  } else if (mode == static_cast<int32_t>(ChannelMode::kSensorMidFreq) ||
             mode == static_cast<int32_t>(ChannelMode::kCmdStream)) {
    profile.capacity = 32;
    profile.write_wait_timeout_us = 1000;
    profile.max_borrowed_samples_per_process = 2;
    profile.adaptive_spin_iterations = 256;
    profile.pretouch_mapping = true;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  } else if (mode == static_cast<int32_t>(ChannelMode::kCmdDiscrete) ||
             mode == static_cast<int32_t>(ChannelMode::kStateGlobal)) {
    profile.capacity = 8;
    profile.write_wait_timeout_us = 1000;
    profile.max_borrowed_samples_per_process = 4;
    profile.adaptive_spin_iterations = 64;
    profile.pretouch_mapping = true;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  } else if (mode == static_cast<int32_t>(ChannelMode::kTFStatic)) {
    profile.capacity = 16;
    profile.write_wait_timeout_us = 1000;
    profile.max_borrowed_samples_per_process = 8;
    profile.adaptive_spin_iterations = 64;
    profile.pretouch_mapping = true;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  } else if (mode == static_cast<int32_t>(ChannelMode::kEvent)) {
    profile.capacity = 64;
    profile.write_wait_timeout_us = 1000;
    profile.max_borrowed_samples_per_process = 8;
    profile.adaptive_spin_iterations = 64;
    profile.pretouch_mapping = true;
    profile.overflow_policy = SHMOverflowPolicy::kDropNew;
  }

  if (requested_capacity != 0) {
    profile.capacity = requested_capacity;
  }
  if (requested_max_borrowed != 0) {
    profile.max_borrowed_samples_per_process = requested_max_borrowed;
  }
  // A medium frame can still make a large ring. Leave its payload pages
  // demand-paged at both ends without changing the shared ring layout.
  constexpr size_t kMaxPretouchBytes = 8U * 1024U * 1024U;
  if (payload_size > kMaxPretouchBytes / profile.capacity) {
    profile.pretouch_mapping = false;
  }
  return profile;
}

namespace detail {

template<typename MsgType>
inline SHMChannelProfile MakeShmOptions(
    const std::string& normalized_topic,
    int32_t style,
    uint32_t capacity,
    bool create_if_missing,
    ShmRingOptions& ring_options,
    ShmTopicOptions& topic_options) {
  const auto profile = Vexis::ShmProfileFromStyle(
      style, sizeof(MsgType), capacity,
      Vexis::SHMTypeTraits<MsgType>::MaxBorrowedSamplesPerProcess());

  ring_options.payload_size = sizeof(MsgType);
  ring_options.type_hash = Vexis::SHMTypeTraits<MsgType>::TypeHash();
  ring_options.type_alignment = alignof(MsgType);
  ring_options.capacity = profile.capacity;
  ring_options.write_wait_timeout_us = profile.write_wait_timeout_us;
  ring_options.max_borrowed_samples_per_process =
      profile.max_borrowed_samples_per_process;
  ring_options.pretouch_mapping = profile.pretouch_mapping;
  ring_options.create_if_missing = create_if_missing;

  topic_options.topic = normalized_topic;
  topic_options.payload_size = sizeof(MsgType);
  topic_options.type_hash = ring_options.type_hash;
  topic_options.type_alignment = ring_options.type_alignment;
  topic_options.capacity = profile.capacity;
  return profile;
}

template<typename MsgType>
struct ShmPublisherState {
  std::shared_ptr<detail::ShmPublisherRegistration> registration;
  ShmRingBuffer ring;
  std::atomic<uint32_t> msg_count{0};
  std::atomic<uint64_t> drop_count{0};
  std::atomic<int64_t> publish_time_nsec{0};
  // Both copied writes and loans reserve latest_sequence + 1 in this ring.
  std::atomic_bool write_loan_active{false};

  bool TryBeginWrite() {
    bool idle = false;
    if (write_loan_active.compare_exchange_strong(
            idle, true, std::memory_order_acquire, std::memory_order_relaxed)) {
      return true;
    }
    drop_count.fetch_add(1, std::memory_order_relaxed);
    return false;
  }

  ~ShmPublisherState() {
    // Stop advertising only after all outstanding write loans have released
    // the ring, then remove the publisher-owned POSIX SHM name.
    ring.Close();
    registration.reset();
  }

  void NotifyData() const {
    if (registration) {
      registration->NotifyData();
    }
  }

  void MarkPublished() {
    NotifyData();
    msg_count.fetch_add(1, std::memory_order_relaxed);
    publish_time_nsec.store(Vexis::detail::RealtimeNowNsec(),
                            std::memory_order_relaxed);
  }
};

template<typename MsgType>
class ShmPublisher;

}  // namespace detail
}  // namespace Vexis

template<typename MsgType>
class SHMWriteLoan {
public:
  SHMWriteLoan() = default;
  ~SHMWriteLoan();

  SHMWriteLoan(const SHMWriteLoan&) = delete;
  SHMWriteLoan& operator=(const SHMWriteLoan&) = delete;

  SHMWriteLoan(SHMWriteLoan&& other) noexcept;
  SHMWriteLoan& operator=(SHMWriteLoan&& other) noexcept;

  MsgType* operator->();
  MsgType& operator*();
  const MsgType* operator->() const;
  const MsgType& operator*() const;
  MsgType& Get();
  const MsgType& Get() const;
  explicit operator bool() const;
  void Reset();
  uint64_t Sequence() const;

private:
  friend class Vexis::detail::ShmPublisher<MsgType>;

  SHMWriteLoan(std::shared_ptr<Vexis::detail::ShmPublisherState<MsgType>> state,
               MsgType* payload,
               uint64_t sequence,
               uint32_t slot_index);

  std::shared_ptr<Vexis::detail::ShmPublisherState<MsgType>> state_;
  MsgType* payload_{nullptr};
  uint64_t sequence_{0};
  uint32_t slot_index_{0};
  bool active_{false};

  bool Commit();
  void Clear() noexcept {
    state_.reset();
    payload_ = nullptr;
    sequence_ = 0;
    slot_index_ = 0;
    active_ = false;
  }
};

namespace Vexis {
namespace detail {

template<typename MsgType>
class ShmPublisher {
public:
  static_assert(std::is_trivially_copyable<MsgType>::value,
                "ShmPublisher requires a trivially copyable type");
  static_assert(std::is_standard_layout<MsgType>::value,
                "ShmPublisher requires a standard-layout type");
  static_assert(alignof(MsgType) <= kShmCacheLine,
                "ShmPublisher message alignment exceeds the SHM slot "
                "alignment");

  ShmPublisher(std::string topic_name,
               int32_t style,
               uint32_t capacity = 0);
  ~ShmPublisher();

  bool Write(const MsgType& data);
  bool Write(SHMWriteLoan<MsgType>&& loan);
  [[nodiscard]] SHMWriteLoan<MsgType> Loan();

  int GetMatchedCount();
  float GetRate();
  Common::Time GetPublishTime();
  uint64_t GetDropCount() const;
  Vexis::SHMRingStats GetShmStats() const;
  std::vector<Vexis::SHMSubscriberInfo> GetSubscriberInfos() const;
  std::vector<Vexis::SHMSlotInfo> GetSlotInfos() const;
  void SetOverflowPolicy(Vexis::SHMOverflowPolicy policy);
  Vexis::SHMOverflowPolicy GetOverflowPolicy() const;
  bool Ok() const noexcept { return state_ != nullptr; }

private:
  void MarkPublished();

  std::shared_ptr<ShmPublisherState<MsgType>> state_;
  bool manager_acquired_{false};
  Vexis::detail::RateTracker rate_;
};

template<typename MsgType>
class ShmSubscriber final
    : private Vexis::detail::SerialCallbackWaitEndpoint {
public:
  static_assert(std::is_trivially_copyable<MsgType>::value,
                "ShmSubscriber requires a trivially copyable type");
  static_assert(std::is_standard_layout<MsgType>::value,
                "ShmSubscriber requires a standard-layout type");
  static_assert(alignof(MsgType) <= kShmCacheLine,
                "ShmSubscriber message alignment exceeds the SHM slot "
                "alignment");

  using Callback = std::function<void(const MsgType&)>;

  ShmSubscriber(Callback handler,
                std::string topic_name,
                int32_t style,
                Vexis::TaskQoS callback_qos = Vexis::TaskQoS::kNone,
                uint32_t capacity = 0);
  ~ShmSubscriber();

  int GetMatchedCount();
  bool IsUpdate(uint16_t msec);
  float GetRate();
  Common::Time GetPublishTime();
  uint64_t GetLostCount() const;
  Vexis::SHMRingStats GetShmStats() const;
  std::vector<Vexis::SHMSubscriberInfo> GetSubscriberInfos() const;
  std::vector<Vexis::SHMSlotInfo> GetSlotInfos() const;
  bool Ok() const noexcept {
    return registry_ != nullptr &&
           running_.load(std::memory_order_acquire);
  }
  bool SetCallbackEnabled(bool enabled) noexcept {
    return callback_gate_.SetEnabled(enabled);
  }
  bool IsCallbackEnabled() const noexcept {
    return callback_gate_.IsEnabled();
  }
  bool IsCurrentCallbackThread() const noexcept {
    return Vexis::detail::SerialCallbackRuntime::IsCurrent(
        receiver_registration_);
  }

  void EnableCache(int capacity);
  void ClearCache();
  std::deque<std::shared_ptr<MsgType>> GetCache(std::size_t num = 0);

private:
  struct Source;
  struct SamplePool;

  bool DispatchAvailable() override;
  Vexis::detail::SerialCallbackWaitTarget BeginWait() override;
  void EndWait() override;
  void WakeWait() override;
  bool HasPendingWork() const noexcept override;
  uint32_t AdaptiveSpinIterations() const noexcept override {
    return adaptive_spin_iterations_;
  }
  void DispatchLoan(const Vexis::ShmRingLoan& loan);
  void DispatchHandler(
      const MsgType& message,
      Vexis::detail::CallbackGate::Ticket callback_ticket);
  void RefreshSources();
  void WakeReceiver();
  std::shared_ptr<SamplePool> EnsureSamplePool();
  std::vector<std::shared_ptr<Source>> SourceSnapshot() const;

  std::shared_ptr<Vexis::detail::ShmTopicRegistry> registry_;
  Vexis::ShmRingOptions ring_options_;
  mutable std::mutex sources_mutex_;
  std::vector<std::shared_ptr<Source>> sources_;
  // Receiver-only snapshot and cursors. The process-wide SHM wait set owns
  // their execution, so no additional locking is required on its hot path.
  std::vector<std::shared_ptr<Source>> receiver_sources_;
  size_t next_source_index_{0};
  int64_t last_topology_refresh_{0};
  uint32_t observed_topology_{0};
  uint32_t adaptive_spin_iterations_{0};
  bool has_unattached_publishers_{false};
  bool has_departing_sources_{false};
  uint64_t subscriber_generation_{0};
  bool manager_acquired_{false};
  Vexis::TaskQoS callback_qos_{Vexis::TaskQoS::kNone};
  Callback handler_;
  std::shared_ptr<const Callback> shared_handler_;
  Vexis::detail::SerialCallbackRuntime::Handle receiver_registration_;
  bool topic_waiter_registered_{false};
  Vexis::ShmRingBuffer* waiting_ring_{nullptr};
  alignas(64) std::atomic_bool running_{false};
  std::atomic<uint32_t> msg_count_{0};
  std::atomic<uint64_t> lost_count_{0};
  std::atomic<int64_t> publish_time_nsec_{0};
  Vexis::detail::RateTracker rate_;
  Vexis::detail::CallbackGate callback_gate_;
  std::mutex cache_init_mutex_;
  std::unique_ptr<Vexis::TypedMessageCache<std::shared_ptr<MsgType>>> cache_pool_;
  std::atomic<Vexis::TypedMessageCache<std::shared_ptr<MsgType>>*>
      cache_pool_ptr_{nullptr};
  std::shared_ptr<SamplePool> sample_pool_;
  std::atomic<SamplePool*> sample_pool_ptr_{nullptr};
};

template<typename MsgType>
class SHMPublisherChannelEndpoint
    : public ChannelEndpoint<
          ShmPublisher<MsgType>,
          MsgType,
          Common::ChannelBase,
          Common::ChannelTransport::kShm,
          Common::ChannelRole::kPublisher> {
  using Backend = ShmPublisher<MsgType>;
  using Base = ChannelEndpoint<Backend,
                               MsgType,
                               Common::ChannelBase,
                               Common::ChannelTransport::kShm,
                               Common::ChannelRole::kPublisher>;

 public:
  using Type = MsgType;

  SHMPublisherChannelEndpoint(
      std::string topic_name,
      const SHMPublisherOptions& options = {});
  SHMPublisherChannelEndpoint(
      const SHMPublisherChannelEndpoint&) = delete;
  SHMPublisherChannelEndpoint& operator=(
      const SHMPublisherChannelEndpoint&) = delete;
  SHMPublisherChannelEndpoint(
      SHMPublisherChannelEndpoint&&) = delete;
  SHMPublisherChannelEndpoint& operator=(
      SHMPublisherChannelEndpoint&&) = delete;

  bool Write(const MsgType& data);
  bool Write(SHMWriteLoan<MsgType>&& loan);
  [[nodiscard]] SHMWriteLoan<MsgType> Loan();

  uint64_t GetDropCount() const;
  Vexis::SHMRingStats GetShmStats() const;
  std::vector<Vexis::SHMSubscriberInfo> GetSubscriberInfos() const;
  std::vector<Vexis::SHMSlotInfo> GetSlotInfos() const;
  void SetOverflowPolicy(Vexis::SHMOverflowPolicy policy);
  Vexis::SHMOverflowPolicy GetOverflowPolicy() const;
};

template<typename MsgType>
class SHMSubscriberChannelEndpoint
    : public SubscriberChannelEndpoint<
          ShmSubscriber<MsgType>,
          MsgType,
          Common::ChannelTransport::kShm> {
  using Base = SubscriberChannelEndpoint<
      ShmSubscriber<MsgType>,
      MsgType,
      Common::ChannelTransport::kShm>;

 public:
  using Type = MsgType;
  using Callback = std::function<void(const MsgType&)>;

  SHMSubscriberChannelEndpoint(
      Callback handler,
      std::string topic_name,
      const SHMSubscriberOptions& options = {});
  SHMSubscriberChannelEndpoint(
      const SHMSubscriberChannelEndpoint&) = delete;
  SHMSubscriberChannelEndpoint& operator=(
      const SHMSubscriberChannelEndpoint&) = delete;
  SHMSubscriberChannelEndpoint(
      SHMSubscriberChannelEndpoint&&) = delete;
  SHMSubscriberChannelEndpoint& operator=(
      SHMSubscriberChannelEndpoint&&) = delete;

  uint64_t GetLostCount() const;
  Vexis::SHMRingStats GetShmStats() const;
  std::vector<Vexis::SHMSubscriberInfo> GetSubscriberInfos() const;
  std::vector<Vexis::SHMSlotInfo> GetSlotInfos() const;
};

}  // namespace detail
}  // namespace Vexis

template<typename MsgType>
struct SHMChannel {
 private:
  SHMChannel() = delete;

 public:
  using Type = MsgType;
  using Callback = std::function<void(const MsgType&)>;
  using PublisherOptions = SHMPublisherOptions;
  using SubscriberOptions = SHMSubscriberOptions;

  using Publisher =
      Vexis::detail::SHMPublisherChannelEndpoint<MsgType>;
  using Subscriber =
      Vexis::detail::SHMSubscriberChannelEndpoint<MsgType>;
};

#include "vexis/detail/shm/shm_publisher.hpp"
#include "vexis/detail/shm/shm_subscriber.hpp"
#include "vexis/detail/shm/shm_channel.hpp"


namespace Vexis {
using ::SHMPublisherOptions;
using ::SHMSubscriberOptions;
using ::SHMWriteLoan;
using ::SHMChannel;
}  // namespace Vexis

#endif  // VEXIS_CHANNEL_SHM_CHANNEL_H_

#ifndef VEXIS_DETAIL_DDS_DDS_SUBSCRIBER_HPP_
#define VEXIS_DETAIL_DDS_DDS_SUBSCRIBER_HPP_

#include <chrono>
#include <cstdlib>
#include <exception>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>

#include "vexis/base/pthread_pool.h"
#include "vexis/base/time_types.h"
#include "vexis/detail/core/dds_runtime_access.hpp"
#include "vexis/detail/dds/dds_match_events.h"

namespace Vexis {
namespace detail {

// Include retained payload storage for Image, PointCloud2 and other IDL
// messages with a variable-length data field. Fixed arrays are already inline.
template<class T>
auto DdsIdleSampleBytes(const T& sample, int)
    -> decltype(sample.data.capacity() * sizeof(typename decltype(sample.data)::value_type)) {
  return sizeof(T) + sample.data.capacity() * sizeof(typename decltype(sample.data)::value_type);
}

template<class T>
constexpr size_t DdsIdleSampleBytes(const T&, ...) {
  return sizeof(T);
}

template<typename PubSubType>
DDSSubscriber<PubSubType>::SubListener::SubListener() :
  is_shutdown_(false), doing_num_(0), callback_active_(0), matched_(0),
  msg_count_(0), rate_(DDSManager::Now(true)) {}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::on_subscription_matched(
    eprosima::fastdds::dds::DataReader*,
    const eprosima::fastdds::dds::SubscriptionMatchedStatus& info) {
  this->matched_ = info.current_count;
  DDSMatchEvents::Notify();
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::Init(std::string topic_name,
                                     int32_t style,
                                     std::string topic_prefix,
                                     std::string filter_say,
                                     Vexis::TaskQoS callback_qos) {
  using namespace eprosima::fastdds::dds;

  this->style_ = style;
  this->listener_.style_ = style;
  this->listener_.callback_qos_ = callback_qos;
  this->participant_ =
      Vexis::detail::DDSRuntimeAccess::AcquireParticipant(style);
  this->participant_acquired_ = this->participant_ != nullptr;
  if (!this->participant_) {
    std::cerr << "Subscriber: no active participant for style " << style
              << std::endl;
    return;
  }

  SubscriberQos sub_qos = SUBSCRIBER_QOS_DEFAULT;
  this->subscriber_ = this->participant_->create_subscriber(sub_qos, nullptr);
  if (!this->subscriber_) {
    std::cerr << "Subscriber: create_subscriber failed" << std::endl;
    return;
  }

  this->message_ = std::make_unique<DDSMessage<PubSubType>>(
      topic_name, topic_prefix, filter_say, this->participant_);
  if (!this->message_->topic_) {
    std::cerr << "Subscriber: create/find topic failed for " << topic_name
              << std::endl;
    return;
  }
  this->topic_name_ = topic_name;
  this->listener_.is_shutdown_.store(false, std::memory_order_release);
  this->listener_.type_ = this->message_->type_;
  this->listener_.doing_num_.store(0, std::memory_order_release);
  DataReaderQos dr_qos = DATAREADER_QOS_DEFAULT;
  this->DefaultQos(dr_qos, topic_name, style, topic_prefix);
}

template<typename PubSubType>
DDSSubscriber<PubSubType>::DDSSubscriber(Callback handler,
                                         std::string topic_name,
                                         int32_t style,
                                         std::string topic_prefix,
                                         std::string filter_say,
                                         Vexis::TaskQoS callback_qos) {
  this->listener_.handler_ = std::move(handler);
  Init(std::move(topic_name), style, std::move(topic_prefix),
       std::move(filter_say), callback_qos);
}

template<typename PubSubType>
DDSSubscriber<PubSubType>::DDSSubscriber(CallbackWithSample handler,
                                         std::string topic_name,
                                         int32_t style,
                                         std::string topic_prefix,
                                         std::string filter_say,
                                         Vexis::TaskQoS callback_qos) {
  this->listener_.handler_with_sample_ = std::move(handler);
  Init(std::move(topic_name), style, std::move(topic_prefix),
       std::move(filter_say), callback_qos);
}

template<typename PubSubType>
DDSSubscriber<PubSubType>::~DDSSubscriber() {
  this->listener_.is_shutdown_.store(true, std::memory_order_seq_cst);
  if (this->reader_) {
    this->reader_->set_listener(nullptr);
  }
  Vexis::detail::SerialCallbackRuntime::Unregister(
      &this->listener_.receiver_registration_);
  this->listener_.reader_ = nullptr;
  {
    std::unique_lock<std::mutex> lock(this->listener_.shutdown_mutex_);
    this->listener_.shutdown_cv_.wait(lock, [this] {
      return this->listener_.doing_num_.load(std::memory_order_acquire) == 0 &&
             this->listener_.callback_active_.load(std::memory_order_acquire) == 0;
    });
  }
  if(this->reader_) {
    this->subscriber_->delete_datareader(this->reader_);
    this->reader_ = nullptr;
  }
  this->listener_.ClearSamplePool();
  this->message_.reset();
  if(this->subscriber_) {
    this->participant_->delete_subscriber(this->subscriber_);
    this->subscriber_ = nullptr;
  }
  if(this->cache_pool_) {
    this->listener_.cache_pool_.store(nullptr, std::memory_order_release);
    this->cache_pool_.reset();
  }
  if (this->participant_acquired_) {
    this->participant_acquired_ = false;
    Vexis::detail::DDSRuntimeAccess::ReleaseParticipant(this->style_);
  }
  this->participant_ = nullptr;
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::DefaultQos(eprosima::fastdds::dds::DataReaderQos& qos,
                                           std::string topic_name,
                                           int32_t style,
                                           std::string topic_prefix) {
  using namespace eprosima::fastdds::dds;

  ApplyDdsReaderQos(qos, topic_name, style, topic_prefix,
                    this->message_->type_->is_compute_key_provided);

  eprosima::fastdds::dds::TopicDescription* topic_to_use =
      this->message_->content_filtered_topic_
          ? static_cast<eprosima::fastdds::dds::TopicDescription*>(this->message_->content_filtered_topic_)
          : this->message_->topic_;
  StatusMask status_mask;
  status_mask << StatusMask::subscription_matched()
              << StatusMask::data_available();
  this->reader_ = this->subscriber_->create_datareader(
      topic_to_use, qos, &this->listener_, status_mask);
  if (this->reader_) {
    this->listener_.reader_ = this->reader_;
    this->listener_.receiver_registration_ =
        Vexis::detail::SerialCallbackRuntime::Register(&this->listener_);
    if (!this->listener_.receiver_registration_) {
      this->subscriber_->delete_datareader(this->reader_);
      this->reader_ = nullptr;
      this->listener_.reader_ = nullptr;
    } else {
      // Drain data that may have arrived between DataReader creation and
      // registration of the lightweight availability notification.
      Vexis::detail::SerialCallbackRuntime::Schedule(
          this->listener_.receiver_registration_);
    }
  }
}

template<typename PubSubType>
float DDSSubscriber<PubSubType>::GetRate() {
  return this->listener_.rate_.Read(
      DDSManager::Now(true), this->listener_.msg_count_);
}

template<typename PubSubType>
int DDSSubscriber<PubSubType>::GetMatchedCount() {
  return this->listener_.matched_;
}

template<typename PubSubType>
std::vector<eprosima::fastdds::rtps::GUID_t>
DDSSubscriber<PubSubType>::GetMatchedGuids() const {
  std::vector<eprosima::fastdds::rtps::GUID_t> guids;
  if (!this->reader_) return guids;
  std::vector<eprosima::fastdds::dds::InstanceHandle_t> handles;
  if (this->reader_->get_matched_publications(handles) !=
      eprosima::fastdds::dds::RETCODE_OK) {
    return guids;
  }
  guids.reserve(handles.size());
  for (const auto& handle : handles) {
    guids.push_back(eprosima::fastdds::rtps::iHandle2GUID(handle));
  }
  return guids;
}

template<typename PubSubType>
bool DDSSubscriber<PubSubType>::IsUpdate(uint16_t msec) {
  const int64_t last_nsec =
      this->listener_.publish_time_nsec_.load(std::memory_order_relaxed);
  if (last_nsec <= 0) return false;

  const int64_t now_nsec = Vexis::detail::RealtimeNowNsec();
  return now_nsec >= last_nsec &&
         static_cast<uint64_t>(now_nsec - last_nsec) <=
             static_cast<uint64_t>(msec) * 1000000ULL;
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::on_data_available(
    eprosima::fastdds::dds::DataReader* reader) {
  this->BeginCallback();
  struct NotificationGuard {
    SubListener* listener;
    ~NotificationGuard() { listener->FinishCallback(); }
  } notification_guard{this};
  if (reader == this->reader_ &&
      !this->is_shutdown_.load(std::memory_order_acquire)) {
    Vexis::detail::SerialCallbackRuntime::Schedule(
        this->receiver_registration_);
  }
}

template<typename PubSubType>
bool DDSSubscriber<PubSubType>::SubListener::DispatchAvailable() {
  using namespace eprosima::fastdds::dds;
  constexpr uint32_t kMaxSamplesPerDispatch = 64;
  auto* reader = this->reader_;
  bool needs_reschedule = false;

  if (!reader || this->is_shutdown_.load(std::memory_order_acquire)) {
    return false;
  }

  // Registration, rescheduling and invalid samples can all trigger an empty drain.
  auto received = [this] {
    this->publish_time_nsec_.store(RealtimeNowNsec(), std::memory_order_relaxed);
    this->msg_count_.fetch_add(1, std::memory_order_relaxed);
  };
  const auto mode = ChannelModeFromStyle(this->style_);
  const bool event = mode == ChannelMode::kEvent || mode == ChannelMode::kEventLive;

  if (DDSScopeFromStyle(this->style_) == DDSScope::kZeroCopy) {
    FASTDDS_CONST_SEQUENCE(DataSeq, Type);
    DataSeq data;
    SampleInfoSeq infos;
    // A loan must be fully consumed before yielding to another channel.
    const uint32_t batch = event ? 1 : kMaxSamplesPerDispatch;
    if (eprosima::fastdds::dds::RETCODE_OK ==
        reader->take(data, infos, batch)) {
      needs_reschedule = infos.length() == batch;
      for (LoanableCollection::size_type i = 0; i < infos.length(); ++i) {
        if (infos[i].valid_data &&
            !this->is_shutdown_.load(std::memory_order_acquire)) {
          received();
          this->HandleZeroCopySample(
              infos[i], data[i], this->callback_gate_.Capture());
        }
      }
      reader->return_loan(data, infos);
    }
  } else {
    // Drain cheap event bursts together. After a slow callback, give other
    // endpoints a turn without discarding the rest of the reader history.
    using Clock = std::chrono::steady_clock;
    const auto deadline = event ? Clock::now() + std::chrono::microseconds(250)
                                : Clock::time_point::max();
    const bool use_cache =
        this->cache_pool_.load(std::memory_order_acquire) != nullptr;
    auto* callback_executor =
        Vexis::detail::DDSRuntimeAccess::CallbackExecutor();
    const bool use_pool =
        this->callback_qos_ != Vexis::TaskQoS::kNone &&
        callback_executor != nullptr;

    // The serial path runs exclusively on SerialCallbackRuntime and never lets
    // a sample escape this dispatch. Reuse one dedicated sample without touching
    // sample_pool_mutex_.
    if (!use_cache && !use_pool) {
      if (!this->serial_sample_ && this->type_) {
        this->serial_sample_ = this->type_->create_data();
      }
      void* data = this->serial_sample_;
      if (!data) return false;
      uint32_t taken = 0;
      while (taken < kMaxSamplesPerDispatch &&
             !this->is_shutdown_.load(std::memory_order_acquire)) {
        SampleInfo info;
        if (reader->take_next_sample(data, &info) !=
            eprosima::fastdds::dds::RETCODE_OK) {
          break;
        }
        ++taken;
        if (!info.valid_data ||
            this->is_shutdown_.load(std::memory_order_acquire)) {
          continue;
        }
        received();
        this->InvokeHandlers(
            info, *static_cast<Type*>(data),
            this->callback_gate_.Capture());
        if (event && Clock::now() >= deadline) return true;
      }
      return taken == kMaxSamplesPerDispatch;
    }

    uint32_t taken = 0;
    while (taken < kMaxSamplesPerDispatch &&
           !this->is_shutdown_.load(std::memory_order_acquire)) {
      SampleInfo info;
      // Only an unconsumed sample can be reused here. A valid cached sample
      // stays owned by ProcessData and any copies held by the application.
      void* data = use_cache ? std::exchange(this->serial_sample_, nullptr)
                             : this->AcquireSample();
      if (use_cache && !data) data = this->type_->create_data();
      if (!data) {
        break;
      }

      const bool got_sample = reader->take_next_sample(data, &info) == RETCODE_OK;
      if (got_sample) ++taken;
      if (!got_sample || !info.valid_data || this->is_shutdown_.load(std::memory_order_acquire)) {
        if (use_cache) {
          this->serial_sample_ = data;
        } else {
          this->ReleaseSample(data);
        }
        if (!got_sample) break;
        continue;
      }

      received();
      const auto callback_ticket = this->callback_gate_.Capture();
      if (use_pool && (callback_ticket & 1U) != 0) {
        this->doing_num_.fetch_add(1, std::memory_order_acq_rel);
        if (!callback_executor->AddTask(this->callback_qos_,
            [this, info, data, callback_ticket]() mutable {
              this->Doing(info, data, callback_ticket);
            })) {
          this->Doing(info, data, callback_ticket);
        }
      } else {
        this->ProcessData(info, data, callback_ticket);
      }
      if (event && Clock::now() >= deadline) return true;
    }
    needs_reschedule = taken == kMaxSamplesPerDispatch;
  }
  return needs_reschedule;
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::ProcessData(
    const eprosima::fastdds::dds::SampleInfo& sample_info,
    void* data,
    Vexis::detail::CallbackGate::Ticket callback_ticket) {
  if (!this->is_shutdown_.load(std::memory_order_acquire)) {
    auto* cache_pool =
        this->cache_pool_.load(std::memory_order_acquire);
    if (cache_pool) {
      auto type_support = this->type_;
      auto deleter = [type_support](Type* p) {
        if (p) type_support->delete_data(p);
      };
      std::unique_ptr<Type, decltype(deleter)> owned_data(
          static_cast<Type*>(data), deleter);
      try {
        auto shared_data = std::shared_ptr<Type>(std::move(owned_data));
        cache_pool->PushBack(shared_data);
        this->InvokeHandlers(
            sample_info, *shared_data, callback_ticket);
      } catch (const std::exception& e) {
        std::cerr << "[DDSSubscriber] cache callback error: "
                  << e.what() << std::endl;
      } catch (...) {
        std::cerr << "[DDSSubscriber] cache callback error: unknown exception"
                  << std::endl;
      }
    } else {
      auto* typed_data = static_cast<Type*>(data);
      if (typed_data) {
        this->InvokeHandlers(
            sample_info, *typed_data, callback_ticket);
      }
      this->ReleaseSample(data);
    }
  } else {
    if (this->cache_pool_.load(std::memory_order_acquire)) {
      this->DeleteSample(data);
    } else {
      this->ReleaseSample(data);
    }
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::InvokeHandlers(
    const eprosima::fastdds::dds::SampleInfo& sample_info,
    const Type& data,
    Vexis::detail::CallbackGate::Ticket callback_ticket) noexcept {
  if (this->is_shutdown_.load(std::memory_order_acquire) ||
      !this->callback_gate_.Allows(callback_ticket)) {
    return;
  }
  if (this->handler_) {
    try {
      this->handler_(data);
    } catch (const std::exception& e) {
      std::cerr << "[DDSSubscriber] callback error: " << e.what()
                << std::endl;
    } catch (...) {
      std::cerr << "[DDSSubscriber] callback error: unknown exception"
                << std::endl;
    }
  }
  if (this->handler_with_sample_) {
    try {
      this->handler_with_sample_(sample_info, data);
    } catch (const std::exception& e) {
      std::cerr << "[DDSSubscriber] sample callback error: " << e.what()
                << std::endl;
    } catch (...) {
      std::cerr << "[DDSSubscriber] sample callback error: unknown exception"
                << std::endl;
    }
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::Doing(
    eprosima::fastdds::dds::SampleInfo sample_info,
    void* data,
    Vexis::detail::CallbackGate::Ticket callback_ticket) {
  struct ActiveCallbackGuard {
    explicit ActiveCallbackGuard(const SubListener* current)
        : previous(SubListener::s_active_callback_) {
      SubListener::s_active_callback_ = current;
    }
    ~ActiveCallbackGuard() { SubListener::s_active_callback_ = previous; }
    const SubListener* previous;
  } active_callback(this);
  struct FinishGuard {
    typename DDSSubscriber<PubSubType>::SubListener* listener;
    ~FinishGuard() { listener->FinishDoing(); }
  } finish_guard{this};
  try {
    this->ProcessData(sample_info, data, callback_ticket);
  } catch (const std::exception& e) {
    std::cerr << "[DDSSubscriber] async callback error: "
              << e.what() << std::endl;
  } catch (...) {
    std::cerr << "[DDSSubscriber] async callback error: unknown exception"
              << std::endl;
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::HandleZeroCopySample(
    const eprosima::fastdds::dds::SampleInfo& info,
    const Type& data,
    Vexis::detail::CallbackGate::Ticket callback_ticket) {
  try {
    if (!this->is_shutdown_.load(std::memory_order_acquire)) {
      auto* cache_pool =
          this->cache_pool_.load(std::memory_order_acquire);
      if (cache_pool) {
        if (sizeof(Type) <= kZeroCopyCacheCopyLimitBytes) {
          auto shared_data = std::make_shared<Type>(data);
          cache_pool->PushBack(shared_data);
        } else if (!this->zero_copy_cache_warned_.exchange(
                       true, std::memory_order_relaxed)) {
          std::cerr << "[DDSSubscriber] zero-copy cache skipped for large sample on "
                    << this->cache_topic_name_
                    << " (sample type is " << sizeof(Type)
                    << " bytes; cache would require a deep copy)" << std::endl;
        }
      }
      this->InvokeHandlers(info, data, callback_ticket);
    }
  } catch (const std::exception& e) {
    std::cerr << "[DDSSubscriber] zero-copy callback error: " << e.what() << std::endl;
  } catch (...) {
    std::cerr << "[DDSSubscriber] zero-copy callback error: unknown exception" << std::endl;
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::FinishDoing() {
  if (this->doing_num_.fetch_sub(1, std::memory_order_seq_cst) == 1) {
    this->NotifyShutdownIfIdle();
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::BeginCallback() {
  this->callback_active_.fetch_add(1, std::memory_order_acq_rel);
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::FinishCallback() {
  if (this->callback_active_.fetch_sub(1, std::memory_order_seq_cst) == 1) {
    this->NotifyShutdownIfIdle();
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::NotifyShutdownIfIdle() {
  if (!this->is_shutdown_.load(std::memory_order_seq_cst)) return;
  if (this->doing_num_.load(std::memory_order_acquire) == 0 &&
      this->callback_active_.load(std::memory_order_acquire) == 0) {
    std::lock_guard<std::mutex> lock(this->shutdown_mutex_);
    this->shutdown_cv_.notify_all();
  }
}

template<typename PubSubType>
void* DDSSubscriber<PubSubType>::SubListener::AcquireSample() {
  {
    std::lock_guard<std::mutex> lock(this->sample_pool_mutex_);
    if (!this->sample_pool_.empty()) {
      void* data = this->sample_pool_.back();
      this->sample_pool_.pop_back();
      this->idle_sample_bytes_ -= DdsIdleSampleBytes(*static_cast<Type*>(data), 0);
      return data;
    }
  }
  return this->type_ ? this->type_->create_data() : nullptr;
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::ReleaseSample(void* data) {
  if (!data) return;
  if (this->is_shutdown_.load(std::memory_order_acquire)) {
    this->DeleteSample(data);
    return;
  }

  const size_t bytes = DdsIdleSampleBytes(*static_cast<Type*>(data), 0);
  {
    std::lock_guard<std::mutex> lock(this->sample_pool_mutex_);
    // Keep one reusable sample even for frames larger than the idle budget.
    if (this->sample_pool_.empty() ||
        (this->sample_pool_.size() < kSamplePoolMaxSize &&
         this->idle_sample_bytes_ + bytes <= kSamplePoolMaxBytes)) {
      this->sample_pool_.push_back(data);
      this->idle_sample_bytes_ += bytes;
      return;
    }
  }
  this->DeleteSample(data);
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::DeleteSample(void* data) {
  if (data && this->type_) {
    this->type_->delete_data(data);
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::ClearSamplePool() {
  if (this->serial_sample_) {
    this->DeleteSample(this->serial_sample_);
    this->serial_sample_ = nullptr;
  }
  std::vector<void*> samples;
  {
    std::lock_guard<std::mutex> lock(this->sample_pool_mutex_);
    samples.swap(this->sample_pool_);
    this->idle_sample_bytes_ = 0;
  }
  for (void* data : samples) {
    this->DeleteSample(data);
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::SubListener::SetCache(
    Vexis::TypedMessageCache<std::shared_ptr<Type>>* pool,
    const std::string& topic_name) {
  this->cache_topic_name_ = topic_name;
  this->cache_pool_.store(pool, std::memory_order_release);
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::EnableCache(int capacity) {
  std::lock_guard<std::mutex> lock(this->cache_init_mutex_);
  if (!this->cache_pool_) {
    this->cache_pool_ =
        std::make_unique<Vexis::TypedMessageCache<std::shared_ptr<Type>>>(
            capacity);
    this->listener_.SetCache(this->cache_pool_.get(), this->topic_name_);
  }
}

template<typename PubSubType>
void DDSSubscriber<PubSubType>::ClearCache() {
  auto* cache_pool =
      this->listener_.cache_pool_.load(std::memory_order_acquire);
  if (cache_pool) {
    cache_pool->Clear();
  }
}

template<typename PubSubType>
std::deque<std::shared_ptr<typename DDSSubscriber<PubSubType>::Type>>
DDSSubscriber<PubSubType>::GetCache(std::size_t num) {
  auto* cache_pool =
      this->listener_.cache_pool_.load(std::memory_order_acquire);
  if (cache_pool) {
    return cache_pool->GetAll(num);
  }
  return {};
}

template<typename PubSubType>
std::string DDSSubscriber<PubSubType>::GetTypeName() const {
  if (this->message_) {
    return this->message_->type_.get_type_name();
  }
  return "";
}

template<typename PubSubType>
Common::Time DDSSubscriber<PubSubType>::GetPublishTime() {
  return Vexis::detail::TimeFromNsec(
      this->listener_.publish_time_nsec_.load(std::memory_order_relaxed));
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_SUBSCRIBER_HPP_

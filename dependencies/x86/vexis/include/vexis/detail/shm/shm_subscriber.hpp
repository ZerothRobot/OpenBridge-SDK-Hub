#ifndef VEXIS_DETAIL_SHM_SHM_SUBSCRIBER_HPP_
#define VEXIS_DETAIL_SHM_SHM_SUBSCRIBER_HPP_

#include <algorithm>
#include <iostream>
#include <stdexcept>

#include "vexis/detail/core/shm_runtime_access.hpp"

namespace Vexis {
namespace detail {

template<typename MsgType>
struct ShmSubscriber<MsgType>::Source {
  Vexis::detail::ShmPublisherDescriptor descriptor;
  std::shared_ptr<Vexis::ShmRingBuffer> ring;
  uint64_t next_sequence{1};
  std::atomic_bool live{true};
};

template<typename MsgType>
struct ShmSubscriber<MsgType>::SamplePool
    : std::enable_shared_from_this<SamplePool> {
  // Only idle copies count against this budget. Keep one reusable buffer
  // even for larger frames, so steady-state delivery can avoid reallocating.
  static constexpr size_t kMaxIdleBytes = 8U * 1024U * 1024U;
  static constexpr size_t kMaxIdleSamples =
      std::max<size_t>(1, kMaxIdleBytes / sizeof(MsgType));
  std::mutex mutex;
  std::vector<MsgType*> free_list;
  size_t max_pooled{0};

  SamplePool() { Reserve(16); }

  void Reserve(size_t count) {
    count = std::min(count, kMaxIdleSamples);
    std::lock_guard<std::mutex> lock(mutex);
    if (count > max_pooled) {
      free_list.reserve(count);
      max_pooled = count;
    }
  }

  ~SamplePool() {
    for (auto* ptr : free_list) {
      delete ptr;
    }
  }

  std::shared_ptr<MsgType> Acquire(const MsgType& value) {
    MsgType* raw = nullptr;
    {
      std::lock_guard<std::mutex> lock(mutex);
      if (!free_list.empty()) {
        raw = free_list.back();
        free_list.pop_back();
      }
    }
    if (raw) {
      std::memcpy(raw, &value, sizeof(MsgType));
    } else {
      raw = new MsgType(value);
    }
    auto self = this->shared_from_this();
    return std::shared_ptr<MsgType>(
        raw, [self = std::move(self)](MsgType* ptr) noexcept {
          {
            std::lock_guard<std::mutex> lock(self->mutex);
            if (self->free_list.size() < self->max_pooled) {
              self->free_list.push_back(ptr);
              return;
            }
          }
          delete ptr;
        });
  }
};

template<typename MsgType>
ShmSubscriber<MsgType>::ShmSubscriber(Callback handler,
                                      std::string topic_name,
                                      int32_t style,
                                      Vexis::TaskQoS callback_qos,
                                      uint32_t capacity)
    : handler_(std::move(handler)) {
  if (handler_) {
    shared_handler_ = std::make_shared<const Callback>(handler_);
  }
  const std::string normalized_topic =
      Vexis::detail::ShmRuntimeAccess::BuildTopicName(topic_name);
  callback_qos_ = callback_qos;

  Vexis::detail::ShmTopicOptions topic_options;
  const auto profile = MakeShmOptions<MsgType>(
      normalized_topic, style, capacity, false, ring_options_, topic_options);
  adaptive_spin_iterations_ = profile.adaptive_spin_iterations;
  registry_ = std::make_shared<Vexis::detail::ShmTopicRegistry>();
  if (!registry_->OpenOrCreate(topic_options)) {
    std::cerr << "Failed to open SHM subscriber topic: "
              << normalized_topic << std::endl;
    registry_.reset();
    return;
  }

  subscriber_generation_ = registry_->RegisterSubscriber();
  observed_topology_ = registry_->TopologyValue();
  // Preserve the original constructor guarantee for publishers that already
  // exist: once construction returns, their rings are attached.
  RefreshSources();
  Vexis::detail::ShmRuntimeAccess::AcquireEndpoint();
  manager_acquired_ = true;
  try {
    receiver_registration_ =
        Vexis::detail::SerialCallbackRuntime::RegisterWait(this);
    if (!receiver_registration_) {
      throw std::runtime_error("failed to register SHM receiver");
    }
    running_.store(true, std::memory_order_release);
    WakeReceiver();
  } catch (...) {
    running_.store(false, std::memory_order_release);
    Vexis::detail::SerialCallbackRuntime::Unregister(
        &receiver_registration_);
    registry_.reset();
    manager_acquired_ = false;
    Vexis::detail::ShmRuntimeAccess::ReleaseEndpoint();
    throw;
  }
}

template<typename MsgType>
ShmSubscriber<MsgType>::~ShmSubscriber() {
  running_.store(false, std::memory_order_release);
  WakeReceiver();
  Vexis::detail::SerialCallbackRuntime::Unregister(
      &receiver_registration_);
  {
    std::lock_guard<std::mutex> lock(sources_mutex_);
    sources_.clear();
  }
  registry_.reset();
  cache_pool_ptr_.store(nullptr, std::memory_order_release);
  cache_pool_.reset();
  sample_pool_ptr_.store(nullptr, std::memory_order_release);
  sample_pool_.reset();
  if (manager_acquired_) {
    manager_acquired_ = false;
    Vexis::detail::ShmRuntimeAccess::ReleaseEndpoint();
  }
}

template<typename MsgType>
std::vector<std::shared_ptr<typename ShmSubscriber<MsgType>::Source>>
ShmSubscriber<MsgType>::SourceSnapshot() const {
  std::lock_guard<std::mutex> lock(sources_mutex_);
  return sources_;
}

template<typename MsgType>
void ShmSubscriber<MsgType>::WakeReceiver() {
  if (registry_) {
    registry_->NotifyData();
  }
}

template<typename MsgType>
void ShmSubscriber<MsgType>::RefreshSources() {
  if (!registry_) {
    return;
  }
  // Build the descriptor list against a stable topology generation.  If a
  // publisher joins or leaves while Publishers() is taking its snapshot,
  // retain the generation from before that snapshot so Run() is guaranteed to
  // observe a mismatch and retry instead of accepting an incomplete view.
  std::vector<Vexis::detail::ShmPublisherDescriptor> publishers;
  uint32_t snapshot_topology = 0;
  for (uint32_t attempt = 0; attempt < 4; ++attempt) {
    snapshot_topology = registry_->TopologyValue();
    publishers = registry_->Publishers(false);
    if (registry_->TopologyValue() == snapshot_topology) {
      break;
    }
  }

  bool unattached = false;
  bool departing = false;
  std::lock_guard<std::mutex> lock(sources_mutex_);
  for (const auto& publisher : publishers) {
    const auto existing = std::find_if(
        sources_.begin(), sources_.end(), [&](const auto& source) {
          return source->descriptor.slot == publisher.slot &&
              source->descriptor.generation == publisher.generation;
        });
    if (existing != sources_.end()) {
      (*existing)->live.store(true, std::memory_order_release);
      continue;
    }

    auto source = std::make_shared<Source>();
    source->descriptor = publisher;
    source->ring = std::make_shared<Vexis::ShmRingBuffer>();
    auto options = ring_options_;
    options.name = publisher.ring_name;
    if (!source->ring->OpenOrCreate(options)) {
      unattached = true;
      continue;
    }
    source->ring->AddSubscriber();
    const uint64_t latest = source->ring->LatestSequence();
    if (subscriber_generation_ != 0 &&
        subscriber_generation_ <=
            publisher.subscriber_generation_watermark) {
      const uint32_t ring_capacity = source->ring->Capacity();
      source->next_sequence = latest > ring_capacity
          ? latest - ring_capacity + 1
          : 1;
    } else {
      source->next_sequence = source->ring->SubscriberStartSequence();
    }
    source->ring->UpdateSubscriberCursor(source->next_sequence);
    sources_.emplace_back(std::move(source));
  }

  for (auto& source : sources_) {
    const bool found = std::any_of(
        publishers.begin(), publishers.end(), [&](const auto& publisher) {
          return source->descriptor.slot == publisher.slot &&
              source->descriptor.generation == publisher.generation;
        });
    source->live.store(found, std::memory_order_release);
    if (!found) departing = true;
  }
  has_unattached_publishers_ = unattached;
  has_departing_sources_ = departing;
  observed_topology_ = snapshot_topology;
}

template<typename MsgType>
bool ShmSubscriber<MsgType>::DispatchAvailable() {
  constexpr uint32_t kMaxBurstPerSubscriber = 64;
  constexpr int64_t kTopologyRefreshIntervalNsec =
      100LL * 1000LL * 1000LL;

  if (!registry_ || !running_.load(std::memory_order_acquire)) {
    return false;
  }

  const auto refresh_sources = [&] {
    RefreshSources();
    receiver_sources_ = SourceSnapshot();
    last_topology_refresh_ = Vexis::ShmMonotonicNowNsec();
  };

  const auto source_is_drained = [](const std::shared_ptr<Source>& source) {
    return !source->live.load(std::memory_order_acquire) &&
        source->next_sequence > source->ring->LatestSequence();
  };

  // Source and its ring stay alive through this shared_ptr for the complete
  // read operation.  Removing a descriptor from sources_ can therefore never
  // unmap storage that is still being consumed by this receiver thread.
  uint32_t remaining = kMaxBurstPerSubscriber;
  const auto consume_source = [&](const std::shared_ptr<Source>& source) {
    const uint64_t latest = source->ring->LatestSequence();
    const uint64_t initial_next_sequence = source->next_sequence;
    const uint32_t ring_capacity = source->ring->Capacity();
    if (source->next_sequence + ring_capacity <= latest) {
      const uint64_t new_next = latest - ring_capacity + 1;
      lost_count_.fetch_add(new_next - source->next_sequence,
                            std::memory_order_relaxed);
      source->next_sequence = new_next;
    }

    while (source->next_sequence <= latest && remaining > 0 &&
           running_.load(std::memory_order_acquire)) {
      Vexis::ShmRingLoan raw_loan;
      if (source->ring->TryAcquireForSubscriber(
              source->next_sequence, &raw_loan)) {
        Vexis::ShmRingLoanGuard loan(source->ring.get(), raw_loan);
        DispatchLoan(loan.Loan());
      } else {
        lost_count_.fetch_add(1, std::memory_order_relaxed);
      }
      ++source->next_sequence;
      --remaining;
    }
    if (source->next_sequence != initial_next_sequence) {
      // The cursor is diagnostic state only; slot ownership protects payload
      // lifetime. Publish the final burst position once instead of dirtying a
      // shared process cache line for every frame.
      source->ring->UpdateSubscriberCursor(source->next_sequence);
    }
  };

  const auto prune_drained_sources = [&] {
    const bool needs_prune = std::any_of(
        receiver_sources_.begin(), receiver_sources_.end(),
        source_is_drained);
    if (!needs_prune) {
      return;
    }
    {
      std::lock_guard<std::mutex> lock(sources_mutex_);
      sources_.erase(
          std::remove_if(sources_.begin(), sources_.end(), source_is_drained),
          sources_.end());
    }
    receiver_sources_.erase(
        std::remove_if(receiver_sources_.begin(), receiver_sources_.end(),
                       source_is_drained),
        receiver_sources_.end());
    has_departing_sources_ = std::any_of(
        receiver_sources_.begin(), receiver_sources_.end(),
        [](const auto& s) { return !s->live.load(std::memory_order_acquire); });
  };

  // ShmHeartbeatService maintains topic registries in the background and
  // bumps topology_counter when a publisher joins or dies. Only retry on a
  // timer when a previously advertised publisher could not be attached yet.
  const bool need_retry = last_topology_refresh_ == 0 ||
      (has_unattached_publishers_ &&
       Vexis::ShmMonotonicNowNsec() - last_topology_refresh_ >=
           kTopologyRefreshIntervalNsec);
  if (registry_->TopologyValue() != observed_topology_ || need_retry) {
    refresh_sources();
  }

  const size_t source_count = receiver_sources_.size();
  if (source_count == 1) {
    consume_source(receiver_sources_.front());
  } else if (source_count > 1) {
    // One burst across all publishers, not one per ring. Resume after the
    // source that spent the budget so a hot first ring cannot starve others.
    next_source_index_ %= source_count;
    for (size_t offset = 0; offset < source_count; ++offset) {
      consume_source(receiver_sources_[next_source_index_]);
      if (++next_source_index_ == source_count) next_source_index_ = 0;
      if (remaining == 0) break;
    }
    // When all rings fit in one turn, keep rotating the first ring as well.
    if (remaining != 0) ++next_source_index_;
  }
  if (has_departing_sources_) {
    prune_drained_sources();
  }
  return remaining != kMaxBurstPerSubscriber;
}

template<typename MsgType>
Vexis::detail::SerialCallbackWaitTarget
ShmSubscriber<MsgType>::BeginWait() {
  if (!registry_ || topic_waiter_registered_ || waiting_ring_) return {};

  const std::atomic<uint32_t>* counter = nullptr;
  if (receiver_sources_.size() == 1 &&
      receiver_sources_.front()->live.load(std::memory_order_acquire)) {
    waiting_ring_ = receiver_sources_.front()->ring.get();
    waiting_ring_->AddNotificationWaiter();
    counter = waiting_ring_->NotificationCounter();
  } else {
    registry_->AddDataWaiter();
    topic_waiter_registered_ = true;
    counter = registry_->DataCounter();
  }
  if (!counter) {
    EndWait();
    return {};
  }
  const uint32_t expected = counter->load(std::memory_order_acquire);
  const bool pending =
      registry_->TopologyValue() != observed_topology_ ||
      std::any_of(receiver_sources_.begin(), receiver_sources_.end(),
                  [](const auto& source) {
                    return source->next_sequence <=
                           source->ring->LatestSequence();
                  });
  return {counter, expected, pending};
}

template<typename MsgType>
void ShmSubscriber<MsgType>::EndWait() {
  if (waiting_ring_) {
    waiting_ring_->RemoveNotificationWaiter();
    waiting_ring_ = nullptr;
  }
  if (registry_ && topic_waiter_registered_) {
    registry_->RemoveDataWaiter();
  }
  topic_waiter_registered_ = false;
}

template<typename MsgType>
void ShmSubscriber<MsgType>::WakeWait() {
  if (registry_) registry_->NotifyData();
  for (const auto& source : SourceSnapshot()) {
    source->ring->NotifyAll();
  }
}

template<typename MsgType>
bool ShmSubscriber<MsgType>::HasPendingWork() const noexcept {
  if (!registry_ || !running_.load(std::memory_order_relaxed)) {
    return false;
  }
  if (registry_->TopologyValue() != observed_topology_) {
    return true;
  }
  for (const auto& source : receiver_sources_) {
    if (source->next_sequence <= source->ring->LatestSequence()) {
      return true;
    }
  }
  return false;
}

template<typename MsgType>
std::shared_ptr<typename ShmSubscriber<MsgType>::SamplePool>
ShmSubscriber<MsgType>::EnsureSamplePool() {
  std::lock_guard<std::mutex> lock(cache_init_mutex_);
  if (!sample_pool_) {
    sample_pool_ = std::make_shared<SamplePool>();
    sample_pool_ptr_.store(sample_pool_.get(), std::memory_order_release);
  }
  return sample_pool_;
}

template<typename MsgType>
void ShmSubscriber<MsgType>::DispatchLoan(const Vexis::ShmRingLoan& loan) {
  const auto* msg = static_cast<const MsgType*>(loan.data);
  if (!msg) {
    return;
  }

  msg_count_.fetch_add(1, std::memory_order_relaxed);
  publish_time_nsec_.store(Vexis::detail::RealtimeNowNsec(),
                           std::memory_order_relaxed);

  const auto callback_ticket = callback_gate_.Capture();
  const bool callback_requested =
      (callback_ticket & 1U) != 0 && static_cast<bool>(handler_);
  auto* callback_executor =
      callback_requested &&
              callback_qos_ != Vexis::TaskQoS::kNone
          ? Vexis::detail::ShmRuntimeAccess::CallbackExecutor()
          : nullptr;
  const bool use_pool =
      callback_executor != nullptr;
  auto* cache_pool = cache_pool_ptr_.load(std::memory_order_acquire);
  if (cache_pool || use_pool) {
    auto* pool = sample_pool_ptr_.load(std::memory_order_acquire);
    if (!pool) {
      pool = EnsureSamplePool().get();
    }
    auto msg_ptr = pool->Acquire(*msg);
    if (cache_pool) {
      cache_pool->PushBack(msg_ptr);
    }
    if (use_pool) {
      auto handler = shared_handler_;
      auto callback_permit = callback_gate_.Share(callback_ticket);
      auto task = [handler = std::move(handler), msg_ptr = std::move(msg_ptr),
                   callback_permit]() {
        if (handler && *handler && callback_permit.Allows()) {
          (*handler)(*msg_ptr);
        }
      };
      if (!callback_executor->AddTask(callback_qos_, std::move(task))) {
        DispatchHandler(*msg, callback_ticket);
      }
    } else if (callback_requested) {
      DispatchHandler(*msg_ptr, callback_ticket);
    }
    return;
  }

  if (callback_requested) {
    DispatchHandler(*msg, callback_ticket);
  }
}

template<typename MsgType>
void ShmSubscriber<MsgType>::DispatchHandler(
    const MsgType& message,
    Vexis::detail::CallbackGate::Ticket callback_ticket) {
  try {
    if (callback_gate_.Allows(callback_ticket) && handler_) handler_(message);
  } catch (const std::exception& e) {
    std::cerr << "SHM callback dispatch error: " << e.what()
              << std::endl;
  } catch (...) {
    std::cerr << "SHM callback dispatch error: unknown exception"
              << std::endl;
  }
}

template<typename MsgType>
int ShmSubscriber<MsgType>::GetMatchedCount() {
  int count = 0;
  for (const auto& source : SourceSnapshot()) {
    if (source->live.load(std::memory_order_acquire)) {
      ++count;
    }
  }
  return count;
}

template<typename MsgType>
bool ShmSubscriber<MsgType>::IsUpdate(uint16_t msec) {
  const int64_t last_nsec = publish_time_nsec_.load(std::memory_order_relaxed);
  if (last_nsec <= 0) return false;

  const int64_t now_nsec = Vexis::detail::RealtimeNowNsec();
  return now_nsec >= last_nsec &&
         static_cast<uint64_t>(now_nsec - last_nsec) <=
             static_cast<uint64_t>(msec) * 1000000ULL;
}

template<typename MsgType>
float ShmSubscriber<MsgType>::GetRate() {
  return rate_.Read(SHMManager::Now(true), msg_count_);
}

template<typename MsgType>
Common::Time ShmSubscriber<MsgType>::GetPublishTime() {
  return Vexis::detail::TimeFromNsec(
      publish_time_nsec_.load(std::memory_order_relaxed));
}

template<typename MsgType>
uint64_t ShmSubscriber<MsgType>::GetLostCount() const {
  return lost_count_.load(std::memory_order_relaxed);
}

template<typename MsgType>
Vexis::SHMRingStats ShmSubscriber<MsgType>::GetShmStats() const {
  Vexis::SHMRingStats total;
  for (const auto& source : SourceSnapshot()) {
    const auto stats = source->ring->Stats();
    total.write_count += stats.write_count;
    total.overwrite_count += stats.overwrite_count;
    total.drop_count += stats.drop_count;
    total.blocked_write_count += stats.blocked_write_count;
    total.wait_timeout_count += stats.wait_timeout_count;
    total.abandoned_write_count += stats.abandoned_write_count;
    total.borrow_limit_drop_count += stats.borrow_limit_drop_count;
    total.subscriber_count = std::max(total.subscriber_count,
                                      stats.subscriber_count);
    total.lagging_subscriber_count += stats.lagging_subscriber_count;
    if (total.oldest_subscriber_sequence == 0 ||
        (stats.oldest_subscriber_sequence != 0 &&
         stats.oldest_subscriber_sequence < total.oldest_subscriber_sequence)) {
      total.oldest_subscriber_sequence = stats.oldest_subscriber_sequence;
    }
  }
  return total;
}

template<typename MsgType>
std::vector<Vexis::SHMSubscriberInfo>
ShmSubscriber<MsgType>::GetSubscriberInfos() const {
  std::vector<Vexis::SHMSubscriberInfo> result;
  for (const auto& source : SourceSnapshot()) {
    auto infos = source->ring->SubscriberInfos();
    result.insert(result.end(), infos.begin(), infos.end());
  }
  return result;
}

template<typename MsgType>
std::vector<Vexis::SHMSlotInfo> ShmSubscriber<MsgType>::GetSlotInfos() const {
  std::vector<Vexis::SHMSlotInfo> result;
  for (const auto& source : SourceSnapshot()) {
    auto infos = source->ring->SlotInfos();
    result.insert(result.end(), infos.begin(), infos.end());
  }
  return result;
}

template<typename MsgType>
void ShmSubscriber<MsgType>::EnableCache(int capacity) {
  std::lock_guard<std::mutex> lock(cache_init_mutex_);
  if (cache_pool_) return;
  if (!sample_pool_) {
    sample_pool_ = std::make_shared<SamplePool>();
    sample_pool_ptr_.store(sample_pool_.get(), std::memory_order_release);
  }
  sample_pool_->Reserve(static_cast<size_t>(std::max(1, capacity)) + 4);
  cache_pool_ =
      std::make_unique<Vexis::TypedMessageCache<std::shared_ptr<MsgType>>>(
          capacity);
  cache_pool_ptr_.store(cache_pool_.get(), std::memory_order_release);
}

template<typename MsgType>
void ShmSubscriber<MsgType>::ClearCache() {
  auto* cache_pool = cache_pool_ptr_.load(std::memory_order_acquire);
  if (cache_pool) {
    cache_pool->Clear();
  }
}

template<typename MsgType>
std::deque<std::shared_ptr<MsgType>>
ShmSubscriber<MsgType>::GetCache(std::size_t num) {
  auto* cache_pool = cache_pool_ptr_.load(std::memory_order_acquire);
  if (cache_pool) {
    return cache_pool->GetAll(num);
  }
  return {};
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_SUBSCRIBER_HPP_

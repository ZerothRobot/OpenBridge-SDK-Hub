#ifndef VEXIS_DETAIL_SHM_SHM_PUBLISHER_HPP_
#define VEXIS_DETAIL_SHM_SHM_PUBLISHER_HPP_

#include <iostream>
#include <utility>

#include "vexis/detail/core/shm_runtime_access.hpp"

template<typename MsgType>
SHMWriteLoan<MsgType>::SHMWriteLoan(
    std::shared_ptr<Vexis::detail::ShmPublisherState<MsgType>> state,
    MsgType* payload,
    uint64_t sequence,
    uint32_t slot_index)
    : state_(std::move(state)),
      payload_(payload),
      sequence_(sequence),
      slot_index_(slot_index),
      active_(payload != nullptr) {}

template<typename MsgType>
SHMWriteLoan<MsgType>::~SHMWriteLoan() {
  Reset();
}

template<typename MsgType>
SHMWriteLoan<MsgType>::SHMWriteLoan(SHMWriteLoan&& other) noexcept
    : state_(std::move(other.state_)),
      payload_(other.payload_),
      sequence_(other.sequence_),
      slot_index_(other.slot_index_),
      active_(other.active_) {
  other.Clear();
}

template<typename MsgType>
SHMWriteLoan<MsgType>& SHMWriteLoan<MsgType>::operator=(
    SHMWriteLoan&& other) noexcept {
  if (this != &other) {
    Reset();
    state_ = std::move(other.state_);
    payload_ = other.payload_;
    sequence_ = other.sequence_;
    slot_index_ = other.slot_index_;
    active_ = other.active_;
    other.Clear();
  }
  return *this;
}

template<typename MsgType>
MsgType* SHMWriteLoan<MsgType>::operator->() {
  return payload_;
}

template<typename MsgType>
MsgType& SHMWriteLoan<MsgType>::operator*() {
  return *payload_;
}

template<typename MsgType>
const MsgType* SHMWriteLoan<MsgType>::operator->() const {
  return payload_;
}

template<typename MsgType>
const MsgType& SHMWriteLoan<MsgType>::operator*() const {
  return *payload_;
}

template<typename MsgType>
MsgType& SHMWriteLoan<MsgType>::Get() {
  return *payload_;
}

template<typename MsgType>
const MsgType& SHMWriteLoan<MsgType>::Get() const {
  return *payload_;
}

template<typename MsgType>
SHMWriteLoan<MsgType>::operator bool() const {
  return active_ && payload_ != nullptr && state_ != nullptr;
}

template<typename MsgType>
bool SHMWriteLoan<MsgType>::Commit() {
  if (!state_ || !active_ || !payload_) return false;
  state_->ring.CommitWrite(sequence_, slot_index_);
  state_->MarkPublished();
  state_->write_loan_active.store(false, std::memory_order_release);
  Clear();
  return true;
}

template<typename MsgType>
void SHMWriteLoan<MsgType>::Reset() {
  if (state_ && active_) {
    state_->ring.AbortWrite(sequence_, slot_index_);
    state_->write_loan_active.store(false, std::memory_order_release);
  }
  Clear();
}

template<typename MsgType>
uint64_t SHMWriteLoan<MsgType>::Sequence() const {
  return sequence_;
}

namespace Vexis {
namespace detail {

template<typename MsgType>
ShmPublisher<MsgType>::ShmPublisher(std::string topic_name,
                                    int32_t style,
                                    uint32_t capacity)
    : state_(std::make_shared<ShmPublisherState<MsgType>>()) {
  const std::string normalized_topic =
      Vexis::detail::ShmRuntimeAccess::BuildTopicName(topic_name);

  Vexis::ShmRingOptions options;
  Vexis::detail::ShmTopicOptions topic_options;
  const auto profile = MakeShmOptions<MsgType>(
      normalized_topic, style, capacity, true, options, topic_options);
  state_->registration =
      Vexis::detail::ShmPublisherRegistration::Create(topic_options);
  if (state_->registration) {
    options.name = state_->registration->RingName();
  }
  if (!state_->registration || !state_->ring.OpenOrCreate(options) ||
      !state_->registration->Activate()) {
    std::cerr << "Failed to open SHM publisher topic: "
              << normalized_topic << std::endl;
    state_->ring.Close();
    state_->registration.reset();
    state_.reset();
    return;
  }
  state_->ring.SetOverflowPolicy(profile.overflow_policy);
  Vexis::detail::ShmRuntimeAccess::AcquireEndpoint();
  manager_acquired_ = true;
}

template<typename MsgType>
ShmPublisher<MsgType>::~ShmPublisher() {
  state_.reset();
  if (manager_acquired_) {
    manager_acquired_ = false;
    Vexis::detail::ShmRuntimeAccess::ReleaseEndpoint();
  }
}

template<typename MsgType>
bool ShmPublisher<MsgType>::Write(const MsgType& data) {
  if (!state_ || !state_->TryBeginWrite()) return false;
  const bool written = state_->ring.Write(&data, sizeof(MsgType));
  if (written) {
    MarkPublished();
  } else {
    state_->drop_count.fetch_add(1, std::memory_order_relaxed);
    state_->NotifyData();
  }
  state_->write_loan_active.store(false, std::memory_order_release);
  return written;
}

template<typename MsgType>
bool ShmPublisher<MsgType>::Write(SHMWriteLoan<MsgType>&& loan) {
  if (!state_ || !loan.active_ || !loan.payload_ ||
      loan.state_.get() != state_.get()) {
    // Write consumes a loan even when it came from another publisher. This
    // fail-closed behavior releases the rightful publisher slot immediately.
    loan.Reset();
    return false;
  }
  return loan.Commit();
}

template<typename MsgType>
SHMWriteLoan<MsgType> ShmPublisher<MsgType>::Loan() {
  if (!state_ || !state_->TryBeginWrite()) return {};
  void* payload = nullptr;
  uint64_t sequence = 0;
  uint32_t slot_index = 0;
  if (!state_->ring.BeginWrite(&payload, &sequence, &slot_index)) {
    state_->write_loan_active.store(false, std::memory_order_release);
    state_->drop_count.fetch_add(1, std::memory_order_relaxed);
    state_->NotifyData();
    return {};
  }
  return SHMWriteLoan<MsgType>(
      state_, static_cast<MsgType*>(payload), sequence, slot_index);
}

template<typename MsgType>
void ShmPublisher<MsgType>::MarkPublished() {
  if (state_) state_->MarkPublished();
}

template<typename MsgType>
int ShmPublisher<MsgType>::GetMatchedCount() {
  return state_ ? static_cast<int>(state_->ring.SubscriberCount()) : 0;
}

template<typename MsgType>
float ShmPublisher<MsgType>::GetRate() {
  if (!state_) return 0.0f;
  return rate_.Read(SHMManager::Now(true), state_->msg_count);
}

template<typename MsgType>
Common::Time ShmPublisher<MsgType>::GetPublishTime() {
  const int64_t nsec = state_
      ? state_->publish_time_nsec.load(std::memory_order_relaxed) : 0;
  return Vexis::detail::TimeFromNsec(nsec);
}

template<typename MsgType>
uint64_t ShmPublisher<MsgType>::GetDropCount() const {
  return state_ ? state_->drop_count.load(std::memory_order_relaxed) : 0;
}

template<typename MsgType>
Vexis::SHMRingStats ShmPublisher<MsgType>::GetShmStats() const {
  return state_ ? state_->ring.Stats() : Vexis::SHMRingStats{};
}

template<typename MsgType>
std::vector<Vexis::SHMSubscriberInfo>
ShmPublisher<MsgType>::GetSubscriberInfos() const {
  return state_ ? state_->ring.SubscriberInfos()
                : std::vector<Vexis::SHMSubscriberInfo>{};
}

template<typename MsgType>
std::vector<Vexis::SHMSlotInfo> ShmPublisher<MsgType>::GetSlotInfos() const {
  return state_ ? state_->ring.SlotInfos()
                : std::vector<Vexis::SHMSlotInfo>{};
}

template<typename MsgType>
void ShmPublisher<MsgType>::SetOverflowPolicy(
    Vexis::SHMOverflowPolicy policy) {
  if (state_) state_->ring.SetOverflowPolicy(policy);
}

template<typename MsgType>
Vexis::SHMOverflowPolicy ShmPublisher<MsgType>::GetOverflowPolicy() const {
  return state_ ? state_->ring.OverflowPolicy()
                : Vexis::SHMOverflowPolicy::kDropNew;
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_PUBLISHER_HPP_

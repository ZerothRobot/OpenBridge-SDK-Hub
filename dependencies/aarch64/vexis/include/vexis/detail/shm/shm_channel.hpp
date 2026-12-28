#ifndef VEXIS_DETAIL_SHM_SHM_CHANNEL_HPP_
#define VEXIS_DETAIL_SHM_SHM_CHANNEL_HPP_

#include <memory>
#include <string>
#include <utility>

#include "vexis/detail/core/shm_runtime_access.hpp"

namespace Vexis {
namespace detail {

template<typename MsgType>
SHMPublisherChannelEndpoint<MsgType>::SHMPublisherChannelEndpoint(
    std::string topic_name,
    const SHMPublisherOptions& options)
    : Base(std::make_unique<Backend>(
               topic_name, ChannelStyle(options), options.capacity),
           ShmRuntimeAccess::BuildTopicName(topic_name),
           ChannelStyle(options),
           static_cast<int32_t>(DDSScope::kLocal),
           topic_name) {}

template<typename MsgType>
bool SHMPublisherChannelEndpoint<MsgType>::Write(const MsgType& data) {
  auto publisher = this->AcquireBackend();
  return publisher && publisher->Write(data);
}

template<typename MsgType>
bool SHMPublisherChannelEndpoint<MsgType>::Write(
    SHMWriteLoan<MsgType>&& loan) {
  auto publisher = this->AcquireBackend();
  if (!publisher) {
    loan.Reset();
    return false;
  }
  return publisher->Write(std::move(loan));
}

template<typename MsgType>
SHMWriteLoan<MsgType> SHMPublisherChannelEndpoint<MsgType>::Loan() {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->Loan() : SHMWriteLoan<MsgType>{};
}

template<typename MsgType>
uint64_t SHMPublisherChannelEndpoint<MsgType>::GetDropCount() const {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->GetDropCount() : 0;
}

template<typename MsgType>
Vexis::SHMRingStats
SHMPublisherChannelEndpoint<MsgType>::GetShmStats() const {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->GetShmStats()
                   : Vexis::SHMRingStats{};
}

template<typename MsgType>
std::vector<Vexis::SHMSubscriberInfo>
SHMPublisherChannelEndpoint<MsgType>::GetSubscriberInfos() const {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->GetSubscriberInfos()
                   : std::vector<Vexis::SHMSubscriberInfo>{};
}

template<typename MsgType>
std::vector<Vexis::SHMSlotInfo>
SHMPublisherChannelEndpoint<MsgType>::GetSlotInfos() const {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->GetSlotInfos()
                   : std::vector<Vexis::SHMSlotInfo>{};
}

template<typename MsgType>
void SHMPublisherChannelEndpoint<MsgType>::SetOverflowPolicy(
    Vexis::SHMOverflowPolicy policy) {
  auto publisher = this->AcquireBackend();
  if (publisher) publisher->SetOverflowPolicy(policy);
}

template<typename MsgType>
Vexis::SHMOverflowPolicy
SHMPublisherChannelEndpoint<MsgType>::GetOverflowPolicy() const {
  auto publisher = this->AcquireBackend();
  return publisher ? publisher->GetOverflowPolicy()
                   : Vexis::SHMOverflowPolicy::kDropNew;
}

template<typename MsgType>
SHMSubscriberChannelEndpoint<MsgType>::SHMSubscriberChannelEndpoint(
    Callback handler,
    std::string topic_name,
    const SHMSubscriberOptions& options)
    : Base(std::make_unique<ShmSubscriber<MsgType>>(
               std::move(handler),
               topic_name,
               ChannelStyle(options),
               options.callback_qos,
               options.capacity),
           ShmRuntimeAccess::BuildTopicName(topic_name),
           ChannelStyle(options),
           static_cast<int32_t>(DDSScope::kLocal),
           topic_name) {}

template<typename MsgType>
uint64_t SHMSubscriberChannelEndpoint<MsgType>::GetLostCount() const {
  auto subscriber = this->AcquireBackend();
  return subscriber ? subscriber->GetLostCount() : 0;
}

template<typename MsgType>
Vexis::SHMRingStats
SHMSubscriberChannelEndpoint<MsgType>::GetShmStats() const {
  auto subscriber = this->AcquireBackend();
  return subscriber ? subscriber->GetShmStats()
                    : Vexis::SHMRingStats{};
}

template<typename MsgType>
std::vector<Vexis::SHMSubscriberInfo>
SHMSubscriberChannelEndpoint<MsgType>::GetSubscriberInfos() const {
  auto subscriber = this->AcquireBackend();
  return subscriber ? subscriber->GetSubscriberInfos()
                    : std::vector<Vexis::SHMSubscriberInfo>{};
}

template<typename MsgType>
std::vector<Vexis::SHMSlotInfo>
SHMSubscriberChannelEndpoint<MsgType>::GetSlotInfos() const {
  auto subscriber = this->AcquireBackend();
  return subscriber ? subscriber->GetSlotInfos()
                    : std::vector<Vexis::SHMSlotInfo>{};
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_CHANNEL_HPP_

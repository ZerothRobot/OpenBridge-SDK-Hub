#ifndef VEXIS_DETAIL_DDS_DDS_PUBLISHER_HPP_
#define VEXIS_DETAIL_DDS_DDS_PUBLISHER_HPP_

#include <cstdlib>
#include <iostream>
#include <mutex>
#include <string>

#include "vexis/base/time_types.h"
#include "vexis/detail/core/dds_runtime_access.hpp"
#include "vexis/detail/dds/dds_match_events.h"

namespace Vexis {
namespace detail {

template<typename PubSubType>
DDSPublisher<PubSubType>::PubListener::PubListener()
    : matched_(0), msg_count_(0), rate_(DDSManager::Now(true)) {}

template<typename PubSubType>
void DDSPublisher<PubSubType>::PubListener::on_publication_matched(
  eprosima::fastdds::dds::DataWriter*,
  const eprosima::fastdds::dds::PublicationMatchedStatus& info) {
  this->matched_ = info.current_count;
  DDSMatchEvents::Notify();
  if (reply_matches_ && info.current_count_change != 0) {
    reply_matches_->Update(eprosima::fastdds::rtps::iHandle2GUID(info.last_subscription_handle),
                           info.current_count_change > 0);
  }
}

template<typename PubSubType>
DDSPublisher<PubSubType>::DDSPublisher(std::string topic_name, int32_t style, std::string topic_prefix) {
  using namespace eprosima::fastdds::dds;

  this->style_ = style;
  if (topic_prefix == "rr") listener_.reply_matches_ = std::make_shared<DDSReplyMatches>();
  this->participant_ =
      Vexis::detail::DDSRuntimeAccess::AcquireParticipant(style);
  this->participant_acquired_ = this->participant_ != nullptr;
  if (!this->participant_) {
    std::cerr << "Publisher: no active participant for style " << style
              << std::endl;
    return;
  }

  PublisherQos pub_qos = PUBLISHER_QOS_DEFAULT;
  this->publisher_ = this->participant_->create_publisher(pub_qos, nullptr);
  if (!this->publisher_) {
    std::cerr << "Publisher: create_publisher failed" << std::endl;
    return;
  }

  this->message_ = std::make_unique<DDSMessage<PubSubType>>(
      topic_name, topic_prefix, "", this->participant_);
  if (!this->message_->topic_) {
    std::cerr << "Publisher: create/find topic failed for " << topic_name
              << std::endl;
    return;
  }

  DataWriterQos qos = DATAWRITER_QOS_DEFAULT;
  this->DefaultQos(qos, topic_name, style, topic_prefix);
  this->writer_ = this->publisher_->create_datawriter(
      this->message_->topic_, qos, &this->listener_,
      StatusMask::publication_matched());
}

template<typename PubSubType>
void DDSPublisher<PubSubType>::DefaultQos(eprosima::fastdds::dds::DataWriterQos& qos,
                                           std::string topic_name, int32_t style, std::string topic_prefix) {
  ApplyDdsWriterQos(qos, topic_name, style, topic_prefix);
}

template<typename PubSubType>
DDSPublisher<PubSubType>::~DDSPublisher() {
  if(this->writer_) {
    this->publisher_->delete_datawriter(this->writer_);
    this->writer_ = nullptr;
  }
  this->message_.reset();
  if(this->publisher_) {
    this->participant_->delete_publisher(this->publisher_);
    this->publisher_ = nullptr;
  }
  if (this->participant_acquired_) {
    this->participant_acquired_ = false;
    Vexis::detail::DDSRuntimeAccess::ReleaseParticipant(this->style_);
  }
  this->participant_ = nullptr;
}

template<typename PubSubType>
bool DDSPublisher<PubSubType>::Write(const Type* data) {
  if(!this->writer_ || !data) return false;

  const bool result = this->writer_->write(data) == eprosima::fastdds::dds::RETCODE_OK;

  if (result) {
    this->listener_.msg_count_.fetch_add(1, std::memory_order_relaxed);
    this->listener_.publish_time_nsec_.store(
        Vexis::detail::RealtimeNowNsec(), std::memory_order_relaxed);
  }

  return result;
}

template<typename PubSubType>
bool DDSPublisher<PubSubType>::WriteWithParam(const Type* data, eprosima::fastdds::rtps::WriteParams& param) {
  if(!this->writer_ || !data) return false;

  const bool result = this->writer_->write(data, param) == eprosima::fastdds::dds::RETCODE_OK;

  if (result) {
    this->listener_.msg_count_.fetch_add(1, std::memory_order_relaxed);
    this->listener_.publish_time_nsec_.store(
        Vexis::detail::RealtimeNowNsec(), std::memory_order_relaxed);
  }

  return result;
}

template<typename PubSubType>
typename PubSubType::type* DDSPublisher<PubSubType>::LoanSample() {
  void* sample = nullptr;
  if (DDSScopeFromStyle(this->style_) != DDSScope::kZeroCopy) {
    return nullptr;
  } else {
    if (eprosima::fastdds::dds::RETCODE_OK == writer_->loan_sample(sample)) {
      return static_cast<Type*>(sample);
    }
  }
  return nullptr;
}

template<typename PubSubType>
bool DDSPublisher<PubSubType>::DiscardLoan(Type* data) {
  if (!this->writer_ || !data) return false;
  void* sample = static_cast<void*>(data);
  return eprosima::fastdds::dds::RETCODE_OK ==
      this->writer_->discard_loan(sample);
}

template<typename PubSubType>
void* DDSPublisher<PubSubType>::CreateSample() {
  return this->message_->type_->create_data();
}

template<typename PubSubType>
void DDSPublisher<PubSubType>::DeleteSample(void* data) {
  this->message_->type_->delete_data(data);
}

template<typename PubSubType>
float DDSPublisher<PubSubType>::GetRate() {
  return this->listener_.rate_.Read(
      DDSManager::Now(true), this->listener_.msg_count_);
}

template<typename PubSubType>
int DDSPublisher<PubSubType>::GetMatchedCount() {
  return this->listener_.matched_;
}

template<typename PubSubType>
std::vector<eprosima::fastdds::rtps::GUID_t>
DDSPublisher<PubSubType>::GetMatchedGuids() const {
  std::vector<eprosima::fastdds::rtps::GUID_t> guids;
  if (!this->writer_) return guids;
  std::vector<eprosima::fastdds::dds::InstanceHandle_t> handles;
  if (this->writer_->get_matched_subscriptions(handles) !=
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
std::string DDSPublisher<PubSubType>::GetTypeName() const {
  if (this->message_) {
    return this->message_->type_.get_type_name();
  }
  return "";
}

template<typename PubSubType>
Common::Time DDSPublisher<PubSubType>::GetPublishTime() {
  return Vexis::detail::TimeFromNsec(
      this->listener_.publish_time_nsec_.load(std::memory_order_relaxed));
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_PUBLISHER_HPP_

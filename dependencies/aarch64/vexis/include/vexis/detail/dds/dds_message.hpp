#ifndef VEXIS_DETAIL_DDS_DDS_MESSAGE_HPP_
#define VEXIS_DETAIL_DDS_DDS_MESSAGE_HPP_

#include <atomic>
#include <string>

namespace Vexis {
namespace detail {

template<typename PubSubType>
DDSMessage<PubSubType>::DDSMessage(std::string name,
                                   std::string topic_prefix,
                                   std::string filter_say,
                                   eprosima::fastdds::dds::DomainParticipant* participant)
    : participant_(participant) {
  if(this->participant_) {
    this->type_ = eprosima::fastdds::dds::TypeSupport(new PubSubType);
    this->participant_->register_type(this->type_);

    if(name == "default") {
      name = std::string("rt/") + this->GetMessageName(type_.get_type_name());
    } else {
      if(name.at(0) == '/') {
        name = topic_prefix + name;
      } else {
        name = topic_prefix + "/" + name;
      }
    }
    this->name_ = name;

    eprosima::fastdds::dds::TopicQos qos = eprosima::fastdds::dds::TOPIC_QOS_DEFAULT;
    auto topic = this->participant_->find_topic(this->name_, {0, 1000});
    if(topic) {
      this->topic_ = topic;
    } else {
      this->topic_ = this->participant_->create_topic(
          this->name_,
          this->type_.get_type_name(),
          qos);
    }
    if (!filter_say.empty() && this->topic_) {
      static std::atomic<int> cft_counter{0};
      const std::string unique_cft_name =
          this->name_ + "_Filter_" +
          std::to_string(cft_counter.fetch_add(1, std::memory_order_relaxed));
      this->content_filtered_topic_ =
          this->participant_->create_contentfilteredtopic(
              unique_cft_name,
              this->topic_,
              filter_say,
              {}
          );
    } else {
      this->content_filtered_topic_ = nullptr;
    }
  }
}

template<typename PubSubType>
DDSMessage<PubSubType>::~DDSMessage() {
  if(this->participant_) {
    if(this->content_filtered_topic_) {
      this->participant_->delete_contentfilteredtopic(this->content_filtered_topic_);
    }
    // Topic and registered type are participant-scoped resources and may be
    // shared by several Vexis wrappers. DDSManager removes them exactly once
    // through delete_contained_entities() after the last participant lease.
    this->topic_ = nullptr;
  }
}

template<typename PubSubType>
std::string DDSMessage<PubSubType>::GetMessageName(std::string type_name) {
  size_t last_colon_index = type_name.rfind("::");
  if (last_colon_index != std::string::npos) {
    std::string message_type = type_name.substr(last_colon_index + 2);
    if (!message_type.empty() && message_type.back() == '_') {
      message_type.pop_back();
    }
    return message_type;
  }
  return "";
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_MESSAGE_HPP_

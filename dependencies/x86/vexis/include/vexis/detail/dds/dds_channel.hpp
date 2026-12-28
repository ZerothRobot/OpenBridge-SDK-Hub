#ifndef VEXIS_DETAIL_DDS_DDS_CHANNEL_HPP_
#define VEXIS_DETAIL_DDS_DDS_CHANNEL_HPP_

#include <memory>
#include <string>

namespace Vexis {
namespace detail {

template<typename PubSubType>
DDSPublisherChannelEndpoint<PubSubType>::DDSPublisherChannelEndpoint(
    std::string topic_name,
    const DDSPublisherOptions& options)
    : Base(std::make_unique<Backend>(
               topic_name, ChannelStyle(options), "rt"),
           topic_name,
           ChannelStyle(options),
           static_cast<int32_t>(options.scope),
           topic_name) {}

template<typename PubSubType>
bool DDSPublisherChannelEndpoint<PubSubType>::Write(const Type& data) {
  auto publisher = this->AcquireBackend();
  return publisher && publisher->Write(&data);
}

template<typename PubSubType>
DDSSubscriberChannelEndpoint<PubSubType>::DDSSubscriberChannelEndpoint(
    Callback handler,
    std::string topic_name,
    const DDSSubscriberOptions& options)
    : Base(std::make_unique<DDSSubscriber<PubSubType>>(
               std::move(handler),
               topic_name,
               ChannelStyle(options),
               "rt",
               options.content_filter,
               options.callback_qos),
           topic_name,
           ChannelStyle(options),
           static_cast<int32_t>(options.scope),
           topic_name) {}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_DDS_DDS_CHANNEL_HPP_

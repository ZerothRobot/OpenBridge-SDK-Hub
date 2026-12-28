#ifndef VEXIS_DETAIL_DDS_DDS_QOS_H_
#define VEXIS_DETAIL_DDS_DDS_QOS_H_

#include <fastdds/dds/publisher/qos/DataWriterQos.hpp>
#include <fastdds/dds/subscriber/qos/DataReaderQos.hpp>

#include <cstdint>
#include <string>

#include "vexis/base/channel_types.h"

namespace Vexis::DDSQos {
constexpr int32_t kZeroCopyLoanPoolSamples = 5;
}  // namespace Vexis::DDSQos

namespace Vexis::detail {

// Only the two Fast DDS QoS types are instantiated, independent of the IDL type.
template<typename Qos>
void ApplyCommonDdsChannelQos(Qos& qos, const std::string& topic_name,
                              int32_t style, const std::string& topic_prefix,
                              bool is_writer);

void ApplyDdsWriterQos(eprosima::fastdds::dds::DataWriterQos& qos,
                       const std::string& topic_name, int32_t style,
                       const std::string& topic_prefix);
void ApplyDdsReaderQos(eprosima::fastdds::dds::DataReaderQos& qos,
                       const std::string& topic_name, int32_t style,
                       const std::string& topic_prefix, bool keyed);

}  // namespace Vexis::detail

#endif  // VEXIS_DETAIL_DDS_DDS_QOS_H_

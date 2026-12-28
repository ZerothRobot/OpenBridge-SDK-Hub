#ifndef VEXIS_REGISTRY_TOPIC_CONFIG_H_
#define VEXIS_REGISTRY_TOPIC_CONFIG_H_

#include <cstddef>
#include <cstdint>
#include <string>

#include "vexis/base/channel_types.h"

namespace BagCommon {

enum class SerializationFormat : uint8_t {
  kCDR = 0,
  kMsgPack = 1,
  kRaw = 2,
  kLCM = 3,
  kUnknown = 255
};

inline std::string SerializationFormatToString(SerializationFormat fmt) {
  switch (fmt) {
    case SerializationFormat::kCDR:     return "cdr";
    case SerializationFormat::kMsgPack: return "msgpack";
    case SerializationFormat::kRaw:     return "vexis.raw";
    case SerializationFormat::kLCM:     return "lcm";
    default:                             return "unknown";
  }
}

struct TopicConfig {
  std::string topic_name;
  std::string channel_type;
  SerializationFormat msg_type{SerializationFormat::kCDR};
  int32_t style{Vexis::detail::PackChannelStyle(
      Vexis::ChannelScope::kTransport, ChannelMode::kDefault)};
  int queue_size{100};
  size_t queue_max_bytes{0};
};

}  // namespace BagCommon

namespace Vexis {
using SerializationFormat = BagCommon::SerializationFormat;
using TopicConfig = BagCommon::TopicConfig;
}  // namespace Vexis

#endif  // VEXIS_REGISTRY_TOPIC_CONFIG_H_

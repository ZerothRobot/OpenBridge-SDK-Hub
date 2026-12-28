#ifndef VEXIS_FRAME_CHANNEL_REGISTRY_RUNTIME_H_
#define VEXIS_FRAME_CHANNEL_REGISTRY_RUNTIME_H_

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "vexis/base/channel_base.h"
#include "vexis/registry/timestamp.h"
#include "vexis/registry/topic_config.h"

namespace BagCommon {
struct BagConfig;
}  // namespace BagCommon

namespace Vexis {
namespace ChannelRegistry {

using BagRecordHandler = std::function<void(const void*)>;
using BagRecordFactory =
    std::function<Common::ChannelBase*(const BagCommon::TopicConfig&,
                                       BagRecordHandler)>;
using BagPlayerFactory =
    std::function<Common::ChannelBase*(const BagCommon::TopicConfig&)>;
using BagSerializer =
    std::function<bool(const void*, std::vector<uint8_t>&)>;
using BagDeserializer =
    std::function<bool(const std::byte*, size_t, void*)>;
using BagPublishFunction =
    std::function<bool(Common::ChannelBase*, const std::byte*, size_t)>;

enum class BagChannelTransport : uint8_t {
  kUnknown = 0,
  kDDS,
  kZenoh,
  kShm,
  kLCM
};

struct BagChannelDescriptor {
  std::string channel_type;
  std::string ros2_type_name;
  std::string schema_encoding{"ros2msg"};
  std::string message_encoding{"cdr"};
  std::string schema_content;

  BagRecordFactory create_recorder;
  BagPlayerFactory create_player;
  BagSerializer serialize;
  BagPublishFunction publish;

  // Channel::GetTypeName()/Fast DDS 类型名，用于查询通用时间戳提取器。
  // 保留旧的聚合初始化字段顺序，新能力继续追加在后面。
  std::string timestamp_type_name;

  // 工具层解码与传输层解耦：DDS/Zenoh/SHM 共用。
  BagDeserializer deserialize;
  std::string cpp_type_id;
  BagChannelTransport transport{BagChannelTransport::kUnknown};
  bool supports_uninitialized_reuse{false};
};

bool RegisterBagChannelType(const BagChannelDescriptor& descriptor);
bool GetBagChannelType(const std::string& channel_type,
                       BagChannelDescriptor* descriptor);
// 按 C++ 消息类型查找 MCAP 序列化描述。DDS/Zenoh 对同一消息注册了完全相同的
// schema 和编码时视为同一描述；存在不同编码时要求调用方显式选择注册标签。
bool ResolveBagMessageDescriptor(
    const std::string& cpp_type_id,
    BagChannelDescriptor* descriptor);
std::vector<std::string> ListBagChannelTypes();
bool GetBagChannelTypeForMessage(const std::string& schema_name,
                                 const std::string& message_encoding,
                                 const std::string& cpp_type_id,
                                 BagChannelDescriptor* descriptor);
bool DeserializeBagMessage(const std::string& schema_name,
                           const std::string& message_encoding,
                           const std::string& cpp_type_id,
                           const std::byte* data,
                           size_t size,
                           void* output);

// Fast DDS 注册名转 ROS 2 斜杠名，例如：
// sensor_msgs::msg::dds_::PointCloud2_ -> sensor_msgs/msg/PointCloud2
std::string Ros2NameFromDds(const std::string& dds_type_name);

// BagCtl discovers transport components at runtime. This keeps libvexis_mcap
// independent of DDS, Zenoh and SHM while allowing any installed component to
// contribute record/play support during initialization.
class PlaybackClockPublisher {
 public:
  virtual ~PlaybackClockPublisher() = default;
  virtual bool Publish(uint64_t simulated_time_ns,
                       uint64_t real_time_ns) = 0;
};

struct BagTransportProvider {
  BagChannelTransport transport{BagChannelTransport::kUnknown};
  std::function<bool(const BagCommon::BagConfig&,
                     const std::string&,
                     const std::string&,
                     bool,
                     bool)> initialize;
  std::function<void()> shutdown;
  std::function<std::unique_ptr<PlaybackClockPublisher>()>
      create_clock_publisher;
};

bool RegisterBagTransportProvider(const BagTransportProvider& provider);
// Built-in backends can be owned by the host. Keep this separate from the
// public provider layout so existing type libraries remain loadable.
using BagBackendActive = bool (*)();
bool RegisterManagedBagTransport(const BagTransportProvider& provider,
                                 BagBackendActive active);
BagBackendActive GetBagBackendActive(BagChannelTransport transport);
bool GetBagTransportProvider(BagChannelTransport transport,
                             BagTransportProvider* provider);
std::vector<BagChannelTransport> ListBagTransportProviders();

}  // namespace ChannelRegistry
}  // namespace Vexis

#endif  // VEXIS_FRAME_CHANNEL_REGISTRY_RUNTIME_H_

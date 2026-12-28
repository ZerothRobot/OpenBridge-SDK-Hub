#ifndef VEXIS_BAG_BAG_TYPES_H_
#define VEXIS_BAG_BAG_TYPES_H_

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "vexis/registry/topic_config.h"

namespace BagCommon {

enum class SplitMode : uint8_t {
  kNone = 0,
  kTime = 1,
  kSize = 2
};

struct BagConfig {
  std::string mcap_path;
  std::string mcap_name;
  std::string mcap_compression{"zstd"};
  size_t queue_size{500};
  size_t queue_max_bytes{0};
  size_t mcap_chunk_size_mb{8};
  bool mcap_fastwrite{false};
  SplitMode split_mode{SplitMode::kNone};
  int64_t split_interval_sec{600};
  int64_t split_size_mb{512};
  int64_t keep_recent_files{0};
  std::vector<TopicConfig> topics;
  std::vector<std::string> type_libraries;
  std::vector<std::string> dds_lan_interfaces;
  std::optional<std::vector<std::string>> zenoh_interfaces;
  std::vector<std::string> zenoh_serial_endpoints;
  std::string lcm_url;
  std::unordered_map<std::string, std::unordered_map<std::string, std::string>> topic_metadata;
};

struct TopicInfo {
  std::string topic_name;
  std::string type_name;
  std::string message_encoding;
  SerializationFormat serialization_format{SerializationFormat::kCDR};
  int32_t style{Vexis::detail::PackChannelStyle(
      Vexis::ChannelScope::kTransport, ChannelMode::kDefault)};
  uint64_t message_count{0};
  uint64_t byte_count{0};
};

struct BagInfo {
  std::string file_path;
  uint64_t file_size_bytes{0};
  std::string storage_id{"mcap"};
  double duration_sec{0.0};
  double start_time_sec{0.0};
  double end_time_sec{0.0};
  uint64_t total_messages{0};
  std::vector<TopicInfo> topics;
};

struct RecordMessage {
  std::string topic_name;
  std::string type_name;
  SerializationFormat serialization_format;
  uint64_t log_time_ns{0};
  uint64_t publish_time_ns{0};
  std::vector<uint8_t> data;
  uint16_t channel_id{UINT16_MAX};
};

struct PlayFrame {
  std::string topic_name;
  std::string channel_type;
  int32_t style;
  std::vector<uint8_t> data;
  uint64_t log_time_ns;
};

}  // namespace BagCommon

namespace Vexis {
namespace BagTypes = ::BagCommon;
using BagConfig = BagCommon::BagConfig;
using BagInfo = BagCommon::BagInfo;
using SplitMode = BagCommon::SplitMode;
}  // namespace Vexis

#endif  // VEXIS_BAG_BAG_TYPES_H_

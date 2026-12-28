#ifndef VEXIS_BUILTIN_SHM_BUILTIN_CHANNELS_H_
#define VEXIS_BUILTIN_SHM_BUILTIN_CHANNELS_H_

#include <cstdint>
#include <type_traits>

#include "vexis/transport/shm/shm_channel.h"

#ifndef DEFINE_SHM_RAW_STRUCT_CHANNEL
#define DEFINE_SHM_RAW_STRUCT_CHANNEL(MSG_TYPE, ALIAS_NAME) \
    using ALIAS_NAME = SHMChannel<MSG_TYPE>;
#endif

namespace vexis {
namespace simple_msgs {
namespace msg {

struct SHMRawJointState {
  static constexpr uint32_t kMaxJoints = 25;
  static constexpr uint32_t kMaxNameLength = 10;

  uint64_t sequence;
  int64_t stamp_nsec;
  uint32_t joint_count;
  char names[kMaxJoints][kMaxNameLength];
  double position[kMaxJoints];
  double velocity[kMaxJoints];
  double effort[kMaxJoints];
};

struct SHMRawImage1M {
  static constexpr uint32_t kPayloadSize = 1024U * 1024U;

  uint64_t sequence;
  int64_t stamp_nsec;
  uint32_t size;
  uint32_t width;
  uint32_t height;
  uint8_t data[kPayloadSize];
};

struct SHMRawPointCloud3M {
  static constexpr uint32_t kPayloadSize = 3U * 1024U * 1024U;

  uint64_t sequence;
  int64_t stamp_nsec;
  uint32_t size;
  uint32_t point_step;
  uint32_t point_count;
  uint8_t data[kPayloadSize];
};

}  // namespace msg
}  // namespace simple_msgs
}  // namespace vexis

static_assert(std::is_trivially_copyable<
                  vexis::simple_msgs::msg::SHMRawJointState>::value,
              "SHMRawJointState must stay trivially copyable");
static_assert(std::is_standard_layout<
                  vexis::simple_msgs::msg::SHMRawJointState>::value,
              "SHMRawJointState must stay standard-layout");
static_assert(std::is_trivially_copyable<
                  vexis::simple_msgs::msg::SHMRawImage1M>::value,
              "SHMRawImage1M must stay trivially copyable");
static_assert(std::is_standard_layout<
                  vexis::simple_msgs::msg::SHMRawImage1M>::value,
              "SHMRawImage1M must stay standard-layout");
static_assert(std::is_trivially_copyable<
                  vexis::simple_msgs::msg::SHMRawPointCloud3M>::value,
              "SHMRawPointCloud3M must stay trivially copyable");
static_assert(std::is_standard_layout<
                  vexis::simple_msgs::msg::SHMRawPointCloud3M>::value,
              "SHMRawPointCloud3M must stay standard-layout");

DEFINE_SHM_RAW_STRUCT_CHANNEL(
    vexis::simple_msgs::msg::SHMRawJointState,
    SHMChannelRawJointState)
DEFINE_SHM_RAW_STRUCT_CHANNEL(
    vexis::simple_msgs::msg::SHMRawImage1M,
    SHMChannelRawImage1M)
DEFINE_SHM_RAW_STRUCT_CHANNEL(
    vexis::simple_msgs::msg::SHMRawPointCloud3M,
    SHMChannelRawPointCloud3M)

#endif  // VEXIS_BUILTIN_SHM_BUILTIN_CHANNELS_H_

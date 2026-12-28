#ifndef VEXIS_BASE_CHANNEL_TYPES_H_
#define VEXIS_BASE_CHANNEL_TYPES_H_

#include <stdint.h>
#include <utility>

namespace Common {
enum class ChannelTransport : uint8_t {
  kUnknown = 0,
  kDDS,
  kZenoh,
  kShm,
  kLCM
};

enum class ChannelRole : uint8_t {
  kUnknown = 0,
  kPublisher,
  kSubscriber
};
}  // namespace Common

namespace Vexis {
enum class ChannelScope : int32_t {
  kLocal = 0,
  kLan,
  kNet,
  kTransport,
  kNode,
  kZeroCopy,
};
}  // namespace Vexis

using DDSScope = Vexis::ChannelScope;

enum class ChannelMode : int32_t {
  kDefault = 0x00,

  // 传感器（按频率与带宽划分）
  kSensorHighFreq = 0x100,
  kSensorMidFreq = 0x200,
  kSensorHeavy = 0x300,

  // 指令（按控制周期划分）
  kCmdHighFreq = 0x400,
  kCmdStream = 0x500,
  kCmdDiscrete = 0x600,

  kStateGlobal = 0x700,
  kTFStatic = 0x800,
  kTF = 0x900,
  kSwarmStatus = 0xA00,
  kEvent = 0xB00,
  kEventLive = 0xC00,  // DDS 可靠事件，晚加入者不回放历史
};

namespace Vexis {
using ::ChannelMode;
using ChannelTransport = Common::ChannelTransport;
using ChannelRole = Common::ChannelRole;

namespace detail {

constexpr int32_t PackChannelStyle(ChannelScope scope,
                                   ChannelMode mode) noexcept {
  return static_cast<int32_t>(scope) | static_cast<int32_t>(mode);
}

constexpr ChannelScope ChannelScopeFromStyle(int32_t style) noexcept {
  return static_cast<ChannelScope>(style & 0xFF);
}

constexpr DDSScope DDSScopeFromStyle(int32_t style) noexcept {
  return ChannelScopeFromStyle(style);
}

constexpr ChannelMode ChannelModeFromStyle(int32_t style) noexcept {
  return static_cast<ChannelMode>(style & 0xFF00);
}

template<typename Options>
struct ChannelOptionsCodec;

template<typename Options>
constexpr int32_t ChannelStyle(const Options& options) noexcept {
  return ChannelOptionsCodec<Options>::Style(options);
}

template<typename Options, typename... Args>
Options ChannelOptionsFromStyle(int32_t style, Args&&... args) {
  return ChannelOptionsCodec<Options>::FromStyle(
      style, std::forward<Args>(args)...);
}

template<typename Options, typename... Args>
Options ChannelOptionsFromStyle(ChannelMode mode, Args&&... args) {
  return ChannelOptionsCodec<Options>::FromStyle(
      static_cast<int32_t>(mode), std::forward<Args>(args)...);
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_BASE_CHANNEL_TYPES_H_

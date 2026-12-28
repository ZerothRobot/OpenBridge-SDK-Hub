#pragma once
#include "vexis/comms/runtime.h"

namespace open_bridge::comms {
using NodeIdentity = Vexis::Comms::NodeIdentity;

namespace node_config {
// Aligned with /etc/open_bridge/launch.*.toml.
inline constexpr NodeIdentity kImuDriver{"3103/1", "open_bridge/imu"};
inline constexpr NodeIdentity kMcuDriver{"3103/2", "open_bridge/mcu"};
inline constexpr NodeIdentity kJoyDriver{"3103/3", "open_bridge/joy"};
inline constexpr NodeIdentity kRobot{"3103/4", "open_bridge/robot"};
inline constexpr NodeIdentity kConsole{"3104/5", "open_bridge/console"};
inline constexpr NodeIdentity kAudio{"3103/6", "open_bridge/audio"};
inline constexpr NodeIdentity kAudioClient{"3103/7", "open_bridge/audio_client"};
inline constexpr NodeIdentity kRobotClient{"3103/8", "open_bridge/robot_client"};
inline constexpr NodeIdentity kOta{"3105/9", "open_bridge/ota"};
inline constexpr NodeIdentity kVr{"3103/10", "open_bridge/vr"};
inline constexpr NodeIdentity kDriverDataProbe{"3103/91", "open_bridge/driver_data_probe"};
inline constexpr NodeIdentity kMotorZeroing{"3103/92", "open_bridge/motor_zeroing"};
inline constexpr NodeIdentity kFirmwareOta{"3103/93", "open_bridge/firmware_ota"};
inline constexpr NodeIdentity kTools{"3103/99", "open_bridge/tools"};
}  // namespace node_config
}  // namespace open_bridge::comms

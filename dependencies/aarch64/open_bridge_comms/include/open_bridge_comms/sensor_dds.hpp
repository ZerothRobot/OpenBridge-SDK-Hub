#pragma once
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/messages.hpp"
#include "open_bridge_msgs/msg/MotorCommandPubSubTypes.h"
#include "open_bridge_msgs/msg/SensorDataPubSubTypes.h"

namespace open_bridge::comms {

using DdsMotorCommand = vexis::open_bridge_msgs::msg::MotorCommand;
using DDSChannelMotorCommand = DDSChannel<vexis::open_bridge_msgs::msg::MotorCommandPubSubType>;
using ImuDriverState = vexis::open_bridge_msgs::msg::ImuDriverState;
using JoyDriverState = vexis::open_bridge_msgs::msg::JoyDriverState;
using MotorDriverState = vexis::open_bridge_msgs::msg::MotorDriverState;
using DDSChannelImuDriverState = DDSChannel<vexis::open_bridge_msgs::msg::ImuDriverStatePubSubType>;
using DDSChannelJoyDriverState = DDSChannel<vexis::open_bridge_msgs::msg::JoyDriverStatePubSubType>;
using DDSChannelMotorDriverState = DDSChannel<vexis::open_bridge_msgs::msg::MotorDriverStatePubSubType>;

vexis::open_bridge_msgs::msg::DataHeader to_dds(const Header&);
Imu to_dds(const ImuState&);
JointState to_dds(const MotorState&);
void to_dds(const MotorState&, JointState&);
ImuState from_dds(const Imu&, bool arrival_clock = false);
DdsMotorCommand to_dds(const MotorControl&, std::uint64_t activation_id, bool arrival_clock);

bool read_command(const DdsMotorCommand&, MotorControl&, bool arrival_clock,
                  std::int64_t received_ns, double lifetime_seconds);
// Updates measurement fields only; lifecycle, owner and fault metadata come from MotorStatus.
bool read_feedback(const JointState&, MotorState&, bool arrival_clock = false);
bool apply_status(const MotorDriverState&, MotorState&);
std::int64_t stamp_ns(const vexis::std_msgs::msg::Header&);

}  // namespace open_bridge::comms

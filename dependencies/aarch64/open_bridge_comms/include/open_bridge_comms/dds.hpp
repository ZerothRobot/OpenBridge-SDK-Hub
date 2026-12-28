#pragma once
#include "open_bridge_comms/communication.hpp"
#include "open_bridge_comms/services.hpp"
#include "open_bridge_comms/topics.hpp"
#include "vexis/transport/dds/dds_channel.h"
#include "vexis_idl/geometry_msgs/msg/TwistPubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/BatteryStatePubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/ImuPubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/JointStatePubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/JoyPubSubTypes.h"
#include "vexis_idl/std_msgs/msg/Int32PubSubTypes.h"

using DDSChannelBatteryState = DDSChannel<vexis::sensor_msgs::msg::BatteryStatePubSubType>;
using DDSChannelIMU = DDSChannel<vexis::sensor_msgs::msg::ImuPubSubType>;
using DDSChannelJointState = DDSChannel<vexis::sensor_msgs::msg::JointStatePubSubType>;
using DDSChannelJoy = DDSChannel<vexis::sensor_msgs::msg::JoyPubSubType>;
using DDSChannelStdInt32 = DDSChannel<vexis::std_msgs::msg::Int32PubSubType>;

namespace open_bridge::comms {

using SetBoolRequest = vexis::std_srvs::srv::SetBool_Request;
using SetBoolResponse = vexis::std_srvs::srv::SetBool_Response;
using TriggerRequest = vexis::std_srvs::srv::Trigger_Request;
using TriggerResponse = vexis::std_srvs::srv::Trigger_Response;

using BatteryState = vexis::sensor_msgs::msg::BatteryState;
using Imu = vexis::sensor_msgs::msg::Imu;
using JointState = vexis::sensor_msgs::msg::JointState;
using Joy = vexis::sensor_msgs::msg::Joy;
using RobotCommand = vexis::std_msgs::msg::Int32;
using RobotState = vexis::std_msgs::msg::Int32;
using StrategyStatus = vexis::std_msgs::msg::Int32;
using VrTeleopState = vexis::std_msgs::msg::Int32;
using VrTeleopExitReason = vexis::std_msgs::msg::Int32;
using Twist = vexis::geometry_msgs::msg::Twist;
using VelocitySource = vexis::std_msgs::msg::Int32;

using DDSChannelRobotCommand = DDSChannelStdInt32;
using DDSChannelRobotState = DDSChannelStdInt32;
using DDSChannelStrategyStatus = DDSChannelStdInt32;
using DDSChannelVrTeleopState = DDSChannelStdInt32;
using DDSChannelVrTeleopExitReason = DDSChannelStdInt32;
using DDSChannelJoyData = DDSChannelJoy;
using DDSChannelTwist = DDSChannel<vexis::geometry_msgs::msg::TwistPubSubType>;
using DDSChannelCmdVel = DDSChannelTwist;
using DDSChannelVelocitySource = DDSChannelStdInt32;

struct DdsTopicPolicy {
    ChannelMode mode;
    constexpr DDSPublisherOptions publisher(DDSScope scope = DDSScope::kLan) const {
        return {scope, mode};
    }
    DDSSubscriberOptions subscriber(
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone, DDSScope scope = DDSScope::kLan) const {
        return {scope, mode, qos, {}};
    }
};

inline constexpr DdsTopicPolicy kImuPolicy{ChannelMode::kSensorHighFreq};
inline constexpr DdsTopicPolicy kJointStatePolicy{ChannelMode::kSensorHighFreq};
inline constexpr DdsTopicPolicy kJointTargetPolicy{ChannelMode::kSensorHighFreq};
// MotorCommand validates clock policy, activation token, sequence and expiry in the driver.
// Best-effort latest QoS without wall-clock DDS lifespan avoids discarding remote commands
// before arrival-clock validation runs.
inline constexpr DdsTopicPolicy kMotorCommandPolicy{ChannelMode::kSensorHighFreq};
inline constexpr DdsTopicPolicy kJoyPolicy{ChannelMode::kSensorMidFreq};
inline constexpr DdsTopicPolicy kRobotCommandPolicy{ChannelMode::kCmdDiscrete};
inline constexpr DdsTopicPolicy kStatusPolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kRobotStatePolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kStrategyStatusPolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kVrTeleopStatePolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kVrTeleopExitReasonPolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kCmdVelPolicy{ChannelMode::kSensorMidFreq};
inline constexpr DdsTopicPolicy kVelocitySourcePolicy{ChannelMode::kStateGlobal};

class TopicChannels : protected comms::Channels {
public:
    explicit TopicChannels(internal::RuntimePtr runtime) : runtime_(std::move(runtime)) {}

protected:
    internal::RuntimePtr runtime_;
};

class ServiceEndpoints : protected comms::Services {
public:
    explicit ServiceEndpoints(internal::RuntimePtr runtime) : runtime_(std::move(runtime)) {}

protected:
    internal::RuntimePtr runtime_;
};

}  // namespace open_bridge::comms

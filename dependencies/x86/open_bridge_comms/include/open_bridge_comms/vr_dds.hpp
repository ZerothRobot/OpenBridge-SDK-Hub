#pragma once

#include "open_bridge_comms/dds.hpp"
#include "open_bridge_vr_msgs/msg/BodyFramePubSubTypes.h"
#include "open_bridge_vr_msgs/msg/VrStatusPubSubTypes.h"
#include "vexis_idl/geometry_msgs/msg/PoseStampedPubSubTypes.h"

namespace open_bridge::comms::vr {

using BodyFrame = vexis::open_bridge_vr_msgs::msg::BodyFrame;
using VrStatus = vexis::open_bridge_vr_msgs::msg::VrStatus;
using Pose = vexis::geometry_msgs::msg::Pose;
using PoseStamped = vexis::geometry_msgs::msg::PoseStamped;
using comms::Joy;

using BodyChannel = DDSChannel<vexis::open_bridge_vr_msgs::msg::BodyFramePubSubType>;
using StatusChannel = DDSChannel<vexis::open_bridge_vr_msgs::msg::VrStatusPubSubType>;
using PoseChannel = DDSChannel<vexis::geometry_msgs::msg::PoseStampedPubSubType>;
inline constexpr DdsTopicPolicy kPosePolicy{ChannelMode::kSensorHighFreq};

}  // namespace open_bridge::comms::vr

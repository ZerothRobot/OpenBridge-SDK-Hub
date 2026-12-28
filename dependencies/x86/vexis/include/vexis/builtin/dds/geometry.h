#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/nav_msgs/msg/OdometryPubSubTypes.h"
#include "vexis_idl/geometry_msgs/msg/PoseStampedPubSubTypes.h"
#include "vexis_idl/geometry_msgs/msg/TwistStampedPubSubTypes.h"
#include "vexis_idl/geometry_msgs/msg/AccelStampedPubSubTypes.h"
#include "vexis_idl/geometry_msgs/msg/TransformStampedPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::nav_msgs::msg::OdometryPubSubType, DDSChannelOdom)
DEFINE_DDS_CHANNEL(vexis::geometry_msgs::msg::PoseStampedPubSubType, DDSChannelPose)
DEFINE_DDS_CHANNEL(vexis::geometry_msgs::msg::TwistStampedPubSubType, DDSChannelTwist)
DEFINE_DDS_CHANNEL(vexis::geometry_msgs::msg::AccelStampedPubSubType, DDSChannelAccel)
DEFINE_DDS_CHANNEL(vexis::geometry_msgs::msg::TransformStampedPubSubType, DDSChannelTransform)

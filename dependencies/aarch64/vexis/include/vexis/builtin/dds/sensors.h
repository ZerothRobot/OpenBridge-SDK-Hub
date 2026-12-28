#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/sensor_msgs/msg/PointCloud2PubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/ImuPubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/ImagePubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/CompressedImagePubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/JointStatePubSubTypes.h"
#include "vexis_idl/sensor_msgs/msg/JoyPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::PointCloud2PubSubType, DDSChannelPointCloud2)
DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::ImuPubSubType, DDSChannelIMU)
DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::ImagePubSubType, DDSChannelImage)
DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::CompressedImagePubSubType, DDSChannelCompressedImage)
DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::JointStatePubSubType, DDSChannelJointState)
DEFINE_DDS_CHANNEL(vexis::sensor_msgs::msg::JoyPubSubType, DDSChannelJoy)

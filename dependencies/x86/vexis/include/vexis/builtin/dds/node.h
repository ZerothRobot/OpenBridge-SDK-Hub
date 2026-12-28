#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/utils_msgs/msg/SetNodePubSubTypes.h"
#include "vexis_idl/utils_msgs/msg/NodeStatusPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::utils_msgs::msg::SetNodePubSubType, DDSChannelSetNode)
DEFINE_DDS_CHANNEL(vexis::utils_msgs::msg::NodeStatusPubSubType, DDSChannelNodeStatus)

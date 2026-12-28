#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/tf2_msgs/msg/TFMessagePubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::tf2_msgs::msg::TFMessagePubSubType, DDSChannelTFMessage)

#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/frame_msgs/msg/clockPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::frame_msgs::msg::ClockPubSubType, DDSChannelClock)

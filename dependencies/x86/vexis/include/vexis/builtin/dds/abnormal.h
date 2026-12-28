#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/utils_msgs/msg/AbnormalStatusPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::utils_msgs::msg::AbnormalStatusPubSubType, DDSChannelAbnormalStatus)

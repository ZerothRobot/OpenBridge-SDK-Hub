#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_256PubSubTypes.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_1mPubSubTypes.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_3mPubSubTypes.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_5mPubSubTypes.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_10mPubSubTypes.h"
#include "vexis_idl/zerocopy_msgs/msg/bytes_20mPubSubTypes.h"

DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes256PubSubType, DDSChannelBytes256)
DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes1MPubSubType, DDSChannelBytes1M)
DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes3MPubSubType, DDSChannelBytes3M)
DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes5MPubSubType, DDSChannelBytes5M)
DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes10MPubSubType, DDSChannelBytes10M)
DEFINE_DDS_CHANNEL(vexis::zerocopy_msgs::msg::Bytes20MPubSubType, DDSChannelBytes20M)

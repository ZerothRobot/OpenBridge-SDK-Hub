#pragma once
#include "open_bridge_comms/services.hpp"
#include "open_bridge_msgs/srv/GetMotorLayoutPubSubTypes.h"

namespace open_bridge::comms {

using MotorLayoutRequest = vexis::open_bridge_msgs::srv::GetMotorLayout_Request;
using MotorLayoutResponse = vexis::open_bridge_msgs::srv::GetMotorLayout_Response;
using DDSServiceGetMotorLayout = DDSService<
    vexis::open_bridge_msgs::srv::GetMotorLayout_RequestPubSubType,
    vexis::open_bridge_msgs::srv::GetMotorLayout_ResponsePubSubType>;

}  // namespace open_bridge::comms

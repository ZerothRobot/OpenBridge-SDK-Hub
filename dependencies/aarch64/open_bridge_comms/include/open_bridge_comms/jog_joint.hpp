#pragma once
#include "open_bridge_comms/services.hpp"
#include "open_bridge_msgs/srv/JogJointPubSubTypes.h"

namespace open_bridge::comms {

using JogJointRequest = vexis::open_bridge_msgs::srv::JogJoint_Request;
using JogJointResponse = vexis::open_bridge_msgs::srv::JogJoint_Response;
using DDSServiceJogJoint = DDSService<
    vexis::open_bridge_msgs::srv::JogJoint_RequestPubSubType,
    vexis::open_bridge_msgs::srv::JogJoint_ResponsePubSubType>;

}  // namespace open_bridge::comms

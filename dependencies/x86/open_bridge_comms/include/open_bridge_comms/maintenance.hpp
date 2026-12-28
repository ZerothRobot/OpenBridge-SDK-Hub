#pragma once
#include "open_bridge_comms/services.hpp"
#include "open_bridge_comms/topics.hpp"
#include "open_bridge_msgs/srv/MotorMaintenancePubSubTypes.h"
#include <cstdint>
#include <string>

namespace open_bridge::comms {

using MaintenanceRequest = vexis::open_bridge_msgs::srv::MotorMaintenance_Request;
using MaintenanceResponse = vexis::open_bridge_msgs::srv::MotorMaintenance_Response;
using DDSServiceMotorMaintenance = DDSService<
    vexis::open_bridge_msgs::srv::MotorMaintenance_RequestPubSubType,
    vexis::open_bridge_msgs::srv::MotorMaintenance_ResponsePubSubType>;

}  // namespace open_bridge::comms

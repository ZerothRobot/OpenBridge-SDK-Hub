#pragma once
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_ota_msgs/msg/OtaSystemStatePubSubTypes.h"
#include "open_bridge_ota_msgs/msg/SystemVersionInventoryPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/CancelOtaPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/GetImuInfoPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/GetMcuInfoPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/GetMotorVersionsPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/InspectOtaBundlePubSubTypes.h"
#include "open_bridge_ota_msgs/srv/RebootMcuPowerPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/RevertMcuPubSubTypes.h"
#include "open_bridge_ota_msgs/srv/StartOtaPubSubTypes.h"

namespace open_bridge::comms {

using vexis::open_bridge_ota_msgs::msg::FirmwareVersion;
using vexis::open_bridge_ota_msgs::msg::McuInfo;
using vexis::open_bridge_ota_msgs::msg::McuSlot;
using vexis::open_bridge_ota_msgs::msg::MotorAddress;
using vexis::open_bridge_ota_msgs::msg::MotorOtaItemResult;
using vexis::open_bridge_ota_msgs::msg::MotorVersionInfo;
using vexis::open_bridge_ota_msgs::msg::OtaSystemState;
using vexis::open_bridge_ota_msgs::msg::PackageVersion;
using vexis::open_bridge_ota_msgs::msg::SystemVersionInventory;

using DDSChannelOtaVersions = DDSChannel<
    vexis::open_bridge_ota_msgs::msg::SystemVersionInventoryPubSubType>;
using DDSChannelOtaSystemState = DDSChannel<
    vexis::open_bridge_ota_msgs::msg::OtaSystemStatePubSubType>;

using GetMcuInfoRequest = vexis::open_bridge_ota_msgs::srv::GetMcuInfo_Request;
using GetMcuInfoResponse = vexis::open_bridge_ota_msgs::srv::GetMcuInfo_Response;
using DDSServiceGetMcuInfo = DDSService<
    vexis::open_bridge_ota_msgs::srv::GetMcuInfo_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::GetMcuInfo_ResponsePubSubType>;

using GetImuInfoRequest = vexis::open_bridge_ota_msgs::srv::GetImuInfo_Request;
using GetImuInfoResponse = vexis::open_bridge_ota_msgs::srv::GetImuInfo_Response;
using DDSServiceGetImuInfo = DDSService<
    vexis::open_bridge_ota_msgs::srv::GetImuInfo_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::GetImuInfo_ResponsePubSubType>;

using GetMotorVersionsRequest = vexis::open_bridge_ota_msgs::srv::GetMotorVersions_Request;
using GetMotorVersionsResponse = vexis::open_bridge_ota_msgs::srv::GetMotorVersions_Response;
using DDSServiceGetMotorVersions = DDSService<
    vexis::open_bridge_ota_msgs::srv::GetMotorVersions_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::GetMotorVersions_ResponsePubSubType>;

using RebootMcuPowerRequest = vexis::open_bridge_ota_msgs::srv::RebootMcuPower_Request;
using RebootMcuPowerResponse = vexis::open_bridge_ota_msgs::srv::RebootMcuPower_Response;
using DDSServiceRebootMcuPower = DDSService<
    vexis::open_bridge_ota_msgs::srv::RebootMcuPower_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::RebootMcuPower_ResponsePubSubType>;

using InspectOtaBundleRequest = vexis::open_bridge_ota_msgs::srv::InspectOtaBundle_Request;
using InspectOtaBundleResponse = vexis::open_bridge_ota_msgs::srv::InspectOtaBundle_Response;
using DDSServiceInspectOtaBundle = DDSService<
    vexis::open_bridge_ota_msgs::srv::InspectOtaBundle_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::InspectOtaBundle_ResponsePubSubType>;

using StartOtaRequest = vexis::open_bridge_ota_msgs::srv::StartOta_Request;
using StartOtaResponse = vexis::open_bridge_ota_msgs::srv::StartOta_Response;
using DDSServiceStartOta = DDSService<
    vexis::open_bridge_ota_msgs::srv::StartOta_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::StartOta_ResponsePubSubType>;

using CancelOtaRequest = vexis::open_bridge_ota_msgs::srv::CancelOta_Request;
using CancelOtaResponse = vexis::open_bridge_ota_msgs::srv::CancelOta_Response;
using DDSServiceCancelOta = DDSService<
    vexis::open_bridge_ota_msgs::srv::CancelOta_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::CancelOta_ResponsePubSubType>;

using RevertMcuRequest = vexis::open_bridge_ota_msgs::srv::RevertMcu_Request;
using RevertMcuResponse = vexis::open_bridge_ota_msgs::srv::RevertMcu_Response;
using DDSServiceRevertMcu = DDSService<
    vexis::open_bridge_ota_msgs::srv::RevertMcu_RequestPubSubType,
    vexis::open_bridge_ota_msgs::srv::RevertMcu_ResponsePubSubType>;

}  // namespace open_bridge::comms

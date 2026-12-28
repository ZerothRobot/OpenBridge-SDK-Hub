#pragma once

#include "vexis/builtin/dds/service.h"
#include "vexis_idl/std_srvs/srv/EmptyPubSubTypes.h"
#include "vexis_idl/std_srvs/srv/SetBoolPubSubTypes.h"
#include "vexis_idl/std_srvs/srv/TriggerPubSubTypes.h"

DEFINE_DDS_SERVICE(
    vexis::std_srvs::srv::Empty_RequestPubSubType,
    vexis::std_srvs::srv::Empty_ResponsePubSubType,
    DDSServiceStdEmpty
)

DEFINE_DDS_SERVICE(
    vexis::std_srvs::srv::SetBool_RequestPubSubType,
    vexis::std_srvs::srv::SetBool_ResponsePubSubType,
    DDSServiceStdSetBool
)

DEFINE_DDS_SERVICE(
    vexis::std_srvs::srv::Trigger_RequestPubSubType,
    vexis::std_srvs::srv::Trigger_ResponsePubSubType,
    DDSServiceStdTrigger
)

DEFINE_DDS_SERVICE(
    vexis::std_srvs::srv::SetBool_RequestPubSubType,
    vexis::std_srvs::srv::SetBool_ResponsePubSubType,
    DDSServiceTest
)

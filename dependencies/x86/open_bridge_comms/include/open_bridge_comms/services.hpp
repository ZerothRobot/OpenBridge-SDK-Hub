#pragma once
#include "vexis/transport/dds/dds_service.h"
#include "vexis_idl/std_srvs/srv/SetBoolPubSubTypes.h"
#include "vexis_idl/std_srvs/srv/TriggerPubSubTypes.h"

using DDSServiceStdSetBool = DDSService<vexis::std_srvs::srv::SetBool_RequestPubSubType,
                                       vexis::std_srvs::srv::SetBool_ResponsePubSubType>;
using DDSServiceStdTrigger = DDSService<vexis::std_srvs::srv::Trigger_RequestPubSubType,
                                        vexis::std_srvs::srv::Trigger_ResponsePubSubType>;

namespace open_bridge::comms {

inline constexpr DDSScope kServiceScope = DDSScope::kLan;

template <class Service>
typename Service::ClientOptions service_client_options(DDSScope scope = kServiceScope) {
    typename Service::ClientOptions options;
    options.scope = scope;
    return options;
}

template <class Service>
typename Service::ServerOptions service_server_options(
    Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal, DDSScope scope = kServiceScope) {
    typename Service::ServerOptions options;
    options.scope = scope;
    options.callback_qos = qos;
    return options;
}

}  // namespace open_bridge::comms

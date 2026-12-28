#pragma once
#include "open_bridge_comms/communication.hpp"
#include "open_bridge_ota_msgs/action/UpdateImuFirmwarePubSubTypes.h"
#include "open_bridge_ota_msgs/action/UpdateMcuFirmwarePubSubTypes.h"
#include "open_bridge_ota_msgs/action/UpdateMotorFirmwarePubSubTypes.h"
#include "vexis/transport/dds/dds_action.h"
#include "vexis_idl/action_msgs/msg/GoalStatusArrayPubSubTypes.h"
#include "vexis_idl/action_srvs/srv/CancelGoalPubSubTypes.h"

namespace open_bridge::comms {

using vexis::open_bridge_ota_msgs::msg::FirmwareFeedback;
using vexis::open_bridge_ota_msgs::msg::FirmwareResult;

enum class McuOperation : std::uint8_t { Stage, Confirm, Abort, ArmStored };
enum class MotorOtaOperation : std::uint8_t { Flash, RecoverCheck };

using DDSActionUpdateMcuFirmware = DDSAction<
    vexis::open_bridge_ota_msgs::action::UpdateMcuFirmware_SendGoal_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMcuFirmware_SendGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMcuFirmware_GetResult_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMcuFirmware_GetResult_ResponsePubSubType,
    vexis::action_msgs::srv::CancelGoal_RequestPubSubType,
    vexis::action_msgs::srv::CancelGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMcuFirmware_FeedbackMessagePubSubType,
    vexis::action_msgs::msg::GoalStatusArrayPubSubType>;

using DDSActionUpdateMotorFirmware = DDSAction<
    vexis::open_bridge_ota_msgs::action::UpdateMotorFirmware_SendGoal_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMotorFirmware_SendGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMotorFirmware_GetResult_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMotorFirmware_GetResult_ResponsePubSubType,
    vexis::action_msgs::srv::CancelGoal_RequestPubSubType,
    vexis::action_msgs::srv::CancelGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateMotorFirmware_FeedbackMessagePubSubType,
    vexis::action_msgs::msg::GoalStatusArrayPubSubType>;

using DDSActionUpdateImuFirmware = DDSAction<
    vexis::open_bridge_ota_msgs::action::UpdateImuFirmware_SendGoal_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateImuFirmware_SendGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateImuFirmware_GetResult_RequestPubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateImuFirmware_GetResult_ResponsePubSubType,
    vexis::action_msgs::srv::CancelGoal_RequestPubSubType,
    vexis::action_msgs::srv::CancelGoal_ResponsePubSubType,
    vexis::open_bridge_ota_msgs::action::UpdateImuFirmware_FeedbackMessagePubSubType,
    vexis::action_msgs::msg::GoalStatusArrayPubSubType>;

using UpdateMcuFirmwareGoal = DDSActionUpdateMcuFirmware::Goal;
using UpdateMotorFirmwareGoal = DDSActionUpdateMotorFirmware::Goal;
using UpdateImuFirmwareGoal = DDSActionUpdateImuFirmware::Goal;

class ActionEndpoints : protected Vexis::Comms::Actions {
public:
    explicit ActionEndpoints(internal::RuntimePtr runtime) : runtime_(std::move(runtime)) {}

protected:
    template <class Action>
    ActionServer<Action> MakeLocalServer(
        const typename Action::GoalCallback& goal,
        const typename Action::CancelCallback& cancel,
        const char* name) const {
        typename Action::ServerOptions options;
        options.scope = DDSScope::kLocal;
        options.max_concurrent_goals = 1;
        // Firmware handlers own safe cancellation and only opt in when they
        // supply a callback. A generic DDS cancel must never stop writes.
        if (!cancel) options.accept_cancel = [](const typename Action::Goal&) { return false; };
        return MakeServer<Action>(runtime_, goal, cancel, name, options);
    }

    template <class Action>
    ActionClient<Action> MakeLocalClient(
        const typename Action::ResultCallback& result,
        const typename Action::FeedbackCallback& feedback,
        const char* name) const {
        typename Action::ClientOptions options;
        options.scope = DDSScope::kLocal;
        return MakeClient<Action>(runtime_, result, feedback, name, options);
    }

    internal::RuntimePtr runtime_;
};

}  // namespace open_bridge::comms

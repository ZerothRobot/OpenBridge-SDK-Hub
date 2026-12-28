#pragma once

#include "vexis/builtin/dds/channel.h"
#include "vexis/builtin/dds/service.h"
#include "vexis/transport/dds/dds_action.h"
#include "vexis_idl/unique_identifier_msgs/msg/UUIDPubSubTypes.h"
#include "vexis_idl/action_msgs/msg/GoalInfoPubSubTypes.h"
#include "vexis_idl/action_msgs/msg/GoalStatusPubSubTypes.h"
#include "vexis_idl/action_msgs/msg/GoalStatusArrayPubSubTypes.h"
#include "vexis_idl/action_srvs/srv/CancelGoalPubSubTypes.h"
#include "vexis_idl/action_tutorials_interfaces/action/FibonacciPubSubTypes.h"

#ifndef DEFINE_DDS_ACTION
#define DEFINE_DDS_ACTION(SEND_GOAL_REQ_TYPE, SEND_GOAL_RES_TYPE, \
                                  GET_RESULT_REQ_TYPE, GET_RESULT_RES_TYPE, \
                                  CANCEL_GOAL_REQ_TYPE, CANCEL_GOAL_RES_TYPE, \
                                  FEEDBACK_MSG_TYPE, STATUS_MSG_TYPE, \
                                  ALIAS_NAME) \
    using ALIAS_NAME = DDSAction<SEND_GOAL_REQ_TYPE, SEND_GOAL_RES_TYPE, \
                                        GET_RESULT_REQ_TYPE, GET_RESULT_RES_TYPE, \
                                        CANCEL_GOAL_REQ_TYPE, CANCEL_GOAL_RES_TYPE, \
                                        FEEDBACK_MSG_TYPE, STATUS_MSG_TYPE>;
#endif

// ROS2 Action common types
DEFINE_DDS_CHANNEL(vexis::unique_identifier_msgs::msg::UUIDPubSubType, DDSChannelUUID)
DEFINE_DDS_CHANNEL(vexis::action_msgs::msg::GoalInfoPubSubType, DDSChannelActionGoalInfo)
DEFINE_DDS_CHANNEL(vexis::action_msgs::msg::GoalStatusPubSubType, DDSChannelActionGoalStatus)
DEFINE_DDS_CHANNEL(vexis::action_msgs::msg::GoalStatusArrayPubSubType, DDSChannelActionGoalStatusArray)

DEFINE_DDS_SERVICE(
    vexis::action_msgs::srv::CancelGoal_RequestPubSubType,
    vexis::action_msgs::srv::CancelGoal_ResponsePubSubType,
    DDSServiceCancelGoal
)

// Action tutorial payload types
DEFINE_DDS_CHANNEL(vexis::action_tutorials_interfaces::action::Fibonacci_GoalPubSubType, DDSChannelFibonacciGoal)
DEFINE_DDS_CHANNEL(vexis::action_tutorials_interfaces::action::Fibonacci_ResultPubSubType, DDSChannelFibonacciResult)
DEFINE_DDS_CHANNEL(vexis::action_tutorials_interfaces::action::Fibonacci_FeedbackPubSubType, DDSChannelFibonacciFeedback)
DEFINE_DDS_CHANNEL(vexis::action_tutorials_interfaces::action::Fibonacci_FeedbackMessagePubSubType, DDSChannelFibonacciFeedbackMessage)

DEFINE_DDS_SERVICE(
    vexis::action_tutorials_interfaces::action::Fibonacci_SendGoal_RequestPubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_SendGoal_ResponsePubSubType,
    DDSServiceFibonacciSendGoal
)

DEFINE_DDS_SERVICE(
    vexis::action_tutorials_interfaces::action::Fibonacci_GetResult_RequestPubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_GetResult_ResponsePubSubType,
    DDSServiceFibonacciGetResult
)

DEFINE_DDS_ACTION(
    vexis::action_tutorials_interfaces::action::Fibonacci_SendGoal_RequestPubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_SendGoal_ResponsePubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_GetResult_RequestPubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_GetResult_ResponsePubSubType,
    vexis::action_msgs::srv::CancelGoal_RequestPubSubType,
    vexis::action_msgs::srv::CancelGoal_ResponsePubSubType,
    vexis::action_tutorials_interfaces::action::Fibonacci_FeedbackMessagePubSubType,
    vexis::action_msgs::msg::GoalStatusArrayPubSubType,
    DDSActionFibonacci
)

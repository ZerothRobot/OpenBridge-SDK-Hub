#pragma once
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/maintenance.hpp"
#include "open_bridge_comms/motor_layout.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include "open_bridge_comms/shm.hpp"

namespace open_bridge::comms::detail {

class RobotPublishers : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<SHMChannelMotorControl> MotorCommand() const;
    ChannelPublisher<DDSChannelMotorCommand> MotorCommandDDS() const;
    ChannelPublisher<DDSChannelJointState> JointTarget() const;
    ChannelPublisher<DDSChannelJointState> JointFeedback() const;
};

class RobotSubscribers : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<SHMChannelImu> ImuSamples(
        SHMChannelImu::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<SHMChannelMotorSamples> MotorSamples(
        SHMChannelMotorSamples::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelIMU> Imu(
        DDSChannelIMU::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJointState> MotorFeedback(
        DDSChannelJointState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJoyData> Joy(
        DDSChannelJoyData::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelImuDriverState> ImuStatus(
        DDSChannelImuDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelBatteryState> BatteryState(
        DDSChannelBatteryState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMotorDriverState> MotorStatus(
        DDSChannelMotorDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJoyDriverState> JoyStatus(
        DDSChannelJoyDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class RobotClients : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceClient<DDSServiceStdTrigger> EnableMotors() const;
    ServiceClient<DDSServiceStdTrigger> DisableMotors() const;
    ServiceClient<DDSServiceStdSetBool> SetMotorPower() const;
    ServiceClient<DDSServiceMotorMaintenance> MotorMaintenance() const;
    ServiceClient<DDSServiceGetMotorLayout> GetMotorLayout() const;
};

// The motion SDK borrows the existing endpoint factories of its process node.
struct RobotIo {
    template<class Node>
    explicit RobotIo(const Node& node)
        : channels{node.channels.publisher, node.channels.subscriber},
          services{node.services.client} {}

    struct Channels {
        const RobotPublishers& publisher;
        const RobotSubscribers& subscriber;
    } channels;

    struct Services {
        const RobotClients& client;
    } services;
};

}  // namespace open_bridge::comms::detail

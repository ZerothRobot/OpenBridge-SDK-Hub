#pragma once
#include "open_bridge_comms/actions.hpp"
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/maintenance.hpp"
#include "open_bridge_comms/motor_layout.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/ota_dds.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include "open_bridge_comms/shm.hpp"

namespace open_bridge::comms::mcu_driver {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<SHMChannelMotorSamples> MotorSamples() const;
    ChannelPublisher<DDSChannelJointState> MotorFeedback() const;
    ChannelPublisher<DDSChannelJointState> MotorTarget() const;
    ChannelPublisher<DDSChannelBatteryState> BatteryState() const;
    ChannelPublisher<DDSChannelMotorDriverState> MotorStatus() const;
    ChannelPublisher<DDSChannelMotorDriverState> LocalMotorStatus() const;
};

class SubscriberChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<SHMChannelMotorControl> MotorCommand(
        SHMChannelMotorControl::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMotorCommand> MotorCommandDDS(
        DDSChannelMotorCommand::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceServers final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceServer<DDSServiceStdTrigger> LocalJoyDisable(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdSetBool> LocalJoyPower(
        DDSServiceStdSetBool::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdTrigger> EnableMotors(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdTrigger> DisableMotors(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdSetBool> SetMotorPower(
        DDSServiceStdSetBool::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceMotorMaintenance> MotorMaintenance(
        DDSServiceMotorMaintenance::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceGetMotorLayout> GetMotorLayout(
        DDSServiceGetMotorLayout::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceGetMcuInfo> GetMcuInfo(
        DDSServiceGetMcuInfo::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceGetMotorVersions> GetMotorVersions(
        DDSServiceGetMotorVersions::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceRebootMcuPower> RebootMcuPower(
        DDSServiceRebootMcuPower::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
};

class ActionServers final : public ActionEndpoints {
public:
    using ActionEndpoints::ActionEndpoints;
    ActionServer<DDSActionUpdateMcuFirmware> UpdateMcuFirmware(
        const DDSActionUpdateMcuFirmware::GoalCallback& goal,
        const DDSActionUpdateMcuFirmware::CancelCallback& cancel = {}) const;
    ActionServer<DDSActionUpdateMotorFirmware> UpdateMotorFirmware(
        const DDSActionUpdateMotorFirmware::GoalCallback& goal,
        const DDSActionUpdateMotorFirmware::CancelCallback& cancel = {}) const;
};

struct Channels {
    explicit Channels(internal::RuntimePtr r) : publisher(r), subscriber(std::move(r)) {}
    PublisherChannels publisher;
    SubscriberChannels subscriber;
};

struct Services {
    explicit Services(internal::RuntimePtr r) : server(std::move(r)) {}
    ServiceServers server;
};

struct Actions {
    explicit Actions(internal::RuntimePtr r) : server(std::move(r)) {}
    ActionServers server;
};

class Node final : public NodeBase<Channels, Services, Actions> {
    using Base = NodeBase<Channels, Services, Actions>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::mcu_driver

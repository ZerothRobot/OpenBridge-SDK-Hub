#pragma once
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/maintenance.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include "open_bridge_comms/shm.hpp"

namespace open_bridge::comms::tools {
using Options = NodeOptions;

class SubscriberChannels : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelJointState> MotorFeedback(
        DDSChannelJointState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelStrategyStatus> StrategyStatus(
        DDSChannelStrategyStatus::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceClient<DDSServiceStdTrigger> EnableMotors() const;
    ServiceClient<DDSServiceStdTrigger> DisableMotors() const;
    ServiceClient<DDSServiceMotorMaintenance> MotorMaintenance() const;
    ServiceClient<DDSServiceStdTrigger> StartControl() const;
    ServiceClient<DDSServiceStdTrigger> StopControl() const;
    ServiceClient<DDSServiceStdTrigger> ResetJoints() const;
};

struct Channels {
    explicit Channels(internal::RuntimePtr r) : subscriber(std::move(r)) {}
    SubscriberChannels subscriber;
};

struct Services {
    explicit Services(internal::RuntimePtr r) : client(std::move(r)) {}
    ServiceClients client;
};

class Node final : public NodeBase<Channels, Services> {
    using Base = NodeBase<Channels, Services>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::tools

namespace open_bridge::comms::tools::data_probe {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<SHMChannelMotorControl> MotorCommand() const;
    ChannelPublisher<DDSChannelMotorCommand> MotorCommandDDS() const;
};

class SubscriberChannels final : private tools::SubscriberChannels {
public:
    using tools::SubscriberChannels::SubscriberChannels;
    using tools::SubscriberChannels::MotorFeedback;
    ChannelSubscriber<SHMChannelImu> ImuSamples(
        SHMChannelImu::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<SHMChannelMotorSamples> MotorSamples(
        SHMChannelMotorSamples::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelIMU> Imu(
        DDSChannelIMU::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMotorDriverState> MotorStatus(
        DDSChannelMotorDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients final : private tools::ServiceClients {
public:
    using tools::ServiceClients::ServiceClients;
    using tools::ServiceClients::DisableMotors;
    using tools::ServiceClients::EnableMotors;
};

struct Channels {
    explicit Channels(internal::RuntimePtr r) : publisher(r), subscriber(std::move(r)) {}
    PublisherChannels publisher;
    SubscriberChannels subscriber;
};

struct Services {
    explicit Services(internal::RuntimePtr r) : client(std::move(r)) {}
    ServiceClients client;
};

class Node final : public NodeBase<Channels, Services> {
    using Base = NodeBase<Channels, Services>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::tools::data_probe

namespace open_bridge::comms::tools::motor_zeroing {
using Options = NodeOptions;

class ServiceClients final : private tools::ServiceClients {
public:
    using tools::ServiceClients::ServiceClients;
    using tools::ServiceClients::MotorMaintenance;
};

struct Services {
    explicit Services(internal::RuntimePtr r) : client(std::move(r)) {}
    ServiceClients client;
};

class Node final : public NodeBase<Vexis::Comms::NoChannels, Services> {
    using Base = NodeBase<Vexis::Comms::NoChannels, Services>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::tools::motor_zeroing

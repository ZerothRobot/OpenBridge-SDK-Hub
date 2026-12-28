#pragma once
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/detail/audio_client_endpoints.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/jog_joint.hpp"

// Standard application commands, status and services. Device IO belongs to robot::Node.
namespace open_bridge::comms::robot_app {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelRobotState> RobotState() const;
    ChannelPublisher<DDSChannelStrategyStatus> StrategyStatus() const;
    ChannelPublisher<DDSChannelVrTeleopState> VrTeleopState() const;
    ChannelPublisher<DDSChannelVrTeleopExitReason> VrTeleopExitReason() const;
    ChannelPublisher<DDSChannelVelocitySource> VelocitySource() const;
};

class SubscriberChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelRobotCommand> RobotCommand(
        DDSChannelRobotCommand::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelCmdVel> CmdVel(
        DDSChannelCmdVel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients final : private detail::AudioClientServices {
public:
    using AudioClientServices::AudioClientServices;
    using AudioClientServices::Speak;
};

class ServiceServers final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceServer<DDSServiceStdTrigger> StartControl(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdTrigger> StopControl(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStdTrigger> ResetJoints(
        DDSServiceStdTrigger::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceJogJoint> JogJoint(
        DDSServiceJogJoint::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
};

struct Channels {
    explicit Channels(internal::RuntimePtr r) : publisher(r), subscriber(std::move(r)) {}
    PublisherChannels publisher;
    SubscriberChannels subscriber;
};

struct Services {
    explicit Services(internal::RuntimePtr r) : client(r), server(std::move(r)) {}
    ServiceClients client;
    ServiceServers server;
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
}  // namespace open_bridge::comms::robot_app

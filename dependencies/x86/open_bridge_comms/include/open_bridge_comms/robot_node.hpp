#pragma once
#include "open_bridge_comms/detail/robot_endpoints.hpp"
#include "open_bridge_comms/vr_dds.hpp"
#include "open_bridge_comms/detail/audio_client_endpoints.hpp"

// SDK endpoint factories. Only requested channels and services are created.
namespace open_bridge::comms::robot {
using Options = NodeOptions;

class PublisherChannels final : public detail::RobotPublishers,
                                public detail::AudioClientPublishers {
public:
    explicit PublisherChannels(internal::RuntimePtr runtime)
        : RobotPublishers(runtime), AudioClientPublishers(std::move(runtime)) {}
    ChannelPublisher<DDSChannelRobotCommand> RobotCommand() const;
    ChannelPublisher<DDSChannelCmdVel> CmdVel() const;
};

class SubscriberChannels final : public detail::RobotSubscribers,
                                public detail::AudioClientSubscribers {
public:
    explicit SubscriberChannels(internal::RuntimePtr runtime)
        : RobotSubscribers(runtime), AudioClientSubscribers(std::move(runtime)) {}
    ChannelSubscriber<DDSChannelRobotState> RobotState(
        DDSChannelRobotState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelStrategyStatus> StrategyStatus(
        DDSChannelStrategyStatus::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelVrTeleopState> VrTeleopState(
        DDSChannelVrTeleopState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::BodyChannel> VrBody(
        vr::BodyChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::StatusChannel> VrStatus(
        vr::StatusChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::PoseChannel> VrHeadPose(
        vr::PoseChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::PoseChannel> VrLeftPose(
        vr::PoseChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::PoseChannel> VrRightPose(
        vr::PoseChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJoyData> VrLeftJoy(
        DDSChannelJoyData::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJoyData> VrRightJoy(
        DDSChannelJoyData::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelVelocitySource> VelocitySource(
        DDSChannelVelocitySource::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients final : public detail::RobotClients, public detail::AudioClientServices {
public:
    explicit ServiceClients(internal::RuntimePtr runtime)
        : RobotClients(runtime), AudioClientServices(std::move(runtime)) {}
    ServiceClient<DDSServiceStdTrigger> StartControl() const;
    ServiceClient<DDSServiceStdTrigger> StopControl() const;
    ServiceClient<DDSServiceStdTrigger> ResetJoints() const;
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
    Node(const Options&, NodeIdentity);
    explicit Node(internal::RuntimePtr runtime) : Base(std::move(runtime)) {}
    friend Node Attach(internal::RuntimePtr);
    friend Node InitAudio(const Options&);
    friend Node Init(const Options&);
    friend Node InitClient(const Options&);
};

Node Init(const Options& options = {});
Node InitClient(const Options& options = {});

inline Node InitAudio(const Options& options = {}) {
    return Node(options, node_config::kAudioClient);
}

// Share the Standard application's runtime, including its SHM and local DDS scopes.
inline Node Attach(internal::RuntimePtr runtime) { return Node(std::move(runtime)); }

inline Node InitStandard(const Options& options = {}) {
    return Attach(internal::Runtime::Create(node_config::kRobot, internal::NodeRuntimeOptions(
        NodeOptions{options.topic_namespace, options.enable_pool, options.interfaces, true}, true)));
}
}  // namespace open_bridge::comms::robot

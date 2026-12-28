#pragma once
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/sensor_dds.hpp"

namespace open_bridge::comms::joy_driver {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelJoyData> Joy() const;
    ChannelPublisher<DDSChannelJoyDriverState> Status() const;
};

class SubscriberChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelMotorDriverState> MotorStatus(
        DDSChannelMotorDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceClient<DDSServiceStdTrigger> Disable() const;
    ServiceClient<DDSServiceStdSetBool> Power() const;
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
}  // namespace open_bridge::comms::joy_driver

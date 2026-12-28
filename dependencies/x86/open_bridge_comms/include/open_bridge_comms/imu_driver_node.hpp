#pragma once
#include "open_bridge_comms/actions.hpp"
#include "open_bridge_comms/dds.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/ota_dds.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include "open_bridge_comms/shm.hpp"

namespace open_bridge::comms::imu_driver {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<SHMChannelImu> ImuSamples() const;
    ChannelPublisher<DDSChannelIMU> Imu() const;
    ChannelPublisher<DDSChannelImuDriverState> ImuStatus() const;
};

class SubscriberChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelMotorDriverState> LocalMotorStatus(
        DDSChannelMotorDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceServers final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceServer<DDSServiceGetImuInfo> GetImuInfo(
        DDSServiceGetImuInfo::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
};

class ActionServers final : public ActionEndpoints {
public:
    using ActionEndpoints::ActionEndpoints;
    ActionServer<DDSActionUpdateImuFirmware> UpdateImuFirmware(
        const DDSActionUpdateImuFirmware::GoalCallback& goal,
        const DDSActionUpdateImuFirmware::CancelCallback& cancel = {}) const;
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
}  // namespace open_bridge::comms::imu_driver

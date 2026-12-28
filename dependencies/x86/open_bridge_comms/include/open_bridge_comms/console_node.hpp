#pragma once
#include "open_bridge_comms/detail/audio_client_endpoints.hpp"
#include "open_bridge_comms/jog_joint.hpp"
#include "open_bridge_comms/maintenance.hpp"
#include "open_bridge_comms/motor_layout.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/ota_dds.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include "open_bridge_comms/shm.hpp"
#include "open_bridge_comms/vr_dds.hpp"

namespace open_bridge::comms::console {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelRobotCommand> RobotCommand() const;
};

class SubscriberChannels final : private detail::AudioClientSubscribers {
public:
    using AudioClientSubscribers::AudioClientSubscribers;
    using AudioClientSubscribers::MicPcmDDS;
    using AudioClientSubscribers::MicRawPcmDDS;
    using AudioClientSubscribers::MicRawInfo;
    using AudioClientSubscribers::MicStatus;
    using AudioClientSubscribers::MicWake;
    using AudioClientSubscribers::PlaybackState;
    using AudioClientSubscribers::SpeakerStatus;
    using AudioClientSubscribers::VolumeState;
    ChannelSubscriber<DDSChannelJointState> JointFeedback(
        DDSChannelJointState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<SHMChannelMotorSamples> MotorSamples(
        SHMChannelMotorSamples::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJointState> MotorFeedback(
        DDSChannelJointState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelBatteryState> BatteryState(
        DDSChannelBatteryState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMotorDriverState> MotorStatus(
        DDSChannelMotorDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelImuDriverState> ImuStatus(
        DDSChannelImuDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelJoyDriverState> JoyStatus(
        DDSChannelJoyDriverState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<vr::StatusChannel> VrStatus(
        vr::StatusChannel::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelVrTeleopState> VrTeleopState(
        DDSChannelVrTeleopState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelRobotState> RobotState(
        DDSChannelRobotState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelStrategyStatus> StrategyStatus(
        DDSChannelStrategyStatus::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelOtaVersions> OtaVersions(
        DDSChannelOtaVersions::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelOtaSystemState> OtaState(
        DDSChannelOtaSystemState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceClients final : private detail::AudioClientServices {
public:
    using AudioClientServices::AudioClientServices;
    using AudioClientServices::ControlPlayback;
    using AudioClientServices::PlayAudio;
    using AudioClientServices::SetSpeakerVolume;
    ServiceClient<DDSServiceStdTrigger> DisableMotors() const;
    ServiceClient<DDSServiceMotorMaintenance> MotorMaintenance() const;
    ServiceClient<DDSServiceGetMotorLayout> GetMotorLayout() const;
    ServiceClient<DDSServiceJogJoint> JogJoint() const;
    ServiceClient<DDSServiceGetMcuInfo> GetMcuInfo() const;
    ServiceClient<DDSServiceGetImuInfo> GetImuInfo() const;
    ServiceClient<DDSServiceGetMotorVersions> GetMotorVersions() const;
    ServiceClient<DDSServiceStdTrigger> RefreshVersions() const;
    ServiceClient<DDSServiceInspectOtaBundle> InspectBundle() const;
    ServiceClient<DDSServiceStartOta> StartOta() const;
    ServiceClient<DDSServiceCancelOta> CancelOta() const;
    ServiceClient<DDSServiceRevertMcu> RevertMcu() const;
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
}  // namespace open_bridge::comms::console

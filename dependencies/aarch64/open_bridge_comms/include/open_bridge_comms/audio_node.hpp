#pragma once
#include "open_bridge_comms/audio_dds.hpp"
#include "open_bridge_comms/node_base.hpp"

// Server-side endpoints for the audio daemon process (3103/6).
namespace open_bridge::comms::audio {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelMicPcm> MicPcmDDS() const;
    ChannelPublisher<DDSChannelMicPcm> MicRawPcmDDS() const;
    ChannelPublisher<DDSChannelAudioInfo> MicRawInfo() const;
    ChannelPublisher<DDSChannelMicText> MicText() const;
    ChannelPublisher<DDSChannelAudioWakeEvent> MicWake() const;
    ChannelPublisher<DDSChannelAudioVadEvent> MicVad() const;
    ChannelPublisher<DDSChannelAudioDeviceStatus> MicStatus() const;
    ChannelPublisher<DDSChannelAudioPlaybackState> PlaybackState() const;
    ChannelPublisher<DDSChannelAudioDeviceStatus> SpeakerStatus() const;
    ChannelPublisher<DDSChannelSpeakerVolume> VolumeState() const;
};

class SubscriberChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelSpeakerPcm> SpeakerPcmDDS(
        DDSChannelSpeakerPcm::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class ServiceServers final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceServer<DDSServicePlayAudio> PlayAudio(
        DDSServicePlayAudio::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceSpeak> Speak(
        DDSServiceSpeak::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceControlPlayback> ControlPlayback(
        DDSServiceControlPlayback::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceSetSpeakerVolume> SetSpeakerVolume(
        DDSServiceSetSpeakerVolume::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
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
}  // namespace open_bridge::comms::audio

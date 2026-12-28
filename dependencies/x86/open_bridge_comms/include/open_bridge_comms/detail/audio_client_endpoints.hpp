#pragma once
#include "open_bridge_comms/audio_dds.hpp"

namespace open_bridge::comms::detail {

class AudioClientPublishers : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelSpeakerPcm> SpeakerPcmDDS() const;
};

class AudioClientSubscribers : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelSubscriber<DDSChannelMicPcm> MicPcmDDS(
        DDSChannelMicPcm::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMicPcm> MicRawPcmDDS(
        DDSChannelMicPcm::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioInfo> MicRawInfo(
        DDSChannelAudioInfo::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelMicText> MicText(
        DDSChannelMicText::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioWakeEvent> MicWake(
        DDSChannelAudioWakeEvent::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioVadEvent> MicVad(
        DDSChannelAudioVadEvent::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioDeviceStatus> MicStatus(
        DDSChannelAudioDeviceStatus::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioDeviceStatus> SpeakerStatus(
        DDSChannelAudioDeviceStatus::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelAudioPlaybackState> PlaybackState(
        DDSChannelAudioPlaybackState::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
    ChannelSubscriber<DDSChannelSpeakerVolume> VolumeState(
        DDSChannelSpeakerVolume::Callback callback,
        Vexis::TaskQoS qos = Vexis::TaskQoS::kNone) const;
};

class AudioClientServices : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceClient<DDSServicePlayAudio> PlayAudio() const;
    ServiceClient<DDSServiceSpeak> Speak() const;
    ServiceClient<DDSServiceControlPlayback> ControlPlayback() const;
    ServiceClient<DDSServiceSetSpeakerVolume> SetSpeakerVolume() const;
};

}  // namespace open_bridge::comms::detail

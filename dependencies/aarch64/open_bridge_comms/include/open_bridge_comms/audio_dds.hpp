#pragma once
#include "open_bridge_comms/dds.hpp"
#include "audio_common_msgs/msg/AudioDataStampedPubSubTypes.h"
#include "audio_common_msgs/msg/AudioInfoPubSubTypes.h"
#include "open_bridge_msgs/msg/AudioDeviceStatusPubSubTypes.h"
#include "open_bridge_msgs/msg/AudioPlaybackStatePubSubTypes.h"
#include "open_bridge_msgs/msg/AudioVadEventPubSubTypes.h"
#include "open_bridge_msgs/msg/AudioWakeEventPubSubTypes.h"
#include "open_bridge_msgs/msg/SpeakerPcmPubSubTypes.h"
#include "open_bridge_msgs/srv/ControlPlaybackPubSubTypes.h"
#include "open_bridge_msgs/srv/PlayAudioPubSubTypes.h"
#include "open_bridge_msgs/srv/SetSpeakerVolumePubSubTypes.h"
#include "open_bridge_msgs/srv/SpeakPubSubTypes.h"
#include "vexis_idl/std_msgs/msg/StringPubSubTypes.h"
#include "vexis_idl/std_msgs/msg/UInt8PubSubTypes.h"
#include <cstddef>

namespace open_bridge::comms {

inline constexpr std::size_t kAudioPcmMaxBytes = 16384;

using AudioData = vexis::audio_common_msgs::msg::AudioData;
using AudioDataStamped = vexis::audio_common_msgs::msg::AudioDataStamped;
using AudioInfo = vexis::audio_common_msgs::msg::AudioInfo;
using MicText = vexis::std_msgs::msg::String;
using SpeakerVolume = vexis::std_msgs::msg::UInt8;
using AudioDeviceStatus = vexis::open_bridge_msgs::msg::AudioDeviceStatus;
using AudioPlaybackState = vexis::open_bridge_msgs::msg::AudioPlaybackState;
using AudioVadEvent = vexis::open_bridge_msgs::msg::AudioVadEvent;
using AudioWakeEvent = vexis::open_bridge_msgs::msg::AudioWakeEvent;
using SpeakerPcm = vexis::open_bridge_msgs::msg::SpeakerPcm;

using DDSChannelMicPcm = DDSChannel<vexis::audio_common_msgs::msg::AudioDataStampedPubSubType>;
using DDSChannelAudioInfo = DDSChannel<vexis::audio_common_msgs::msg::AudioInfoPubSubType>;
using DDSChannelMicText = DDSChannel<vexis::std_msgs::msg::StringPubSubType>;
using DDSChannelSpeakerVolume = DDSChannel<vexis::std_msgs::msg::UInt8PubSubType>;
using DDSChannelAudioDeviceStatus = DDSChannel<vexis::open_bridge_msgs::msg::AudioDeviceStatusPubSubType>;
using DDSChannelAudioPlaybackState = DDSChannel<vexis::open_bridge_msgs::msg::AudioPlaybackStatePubSubType>;
using DDSChannelAudioVadEvent = DDSChannel<vexis::open_bridge_msgs::msg::AudioVadEventPubSubType>;
using DDSChannelAudioWakeEvent = DDSChannel<vexis::open_bridge_msgs::msg::AudioWakeEventPubSubType>;
using DDSChannelSpeakerPcm = DDSChannel<vexis::open_bridge_msgs::msg::SpeakerPcmPubSubType>;

using PlayAudioRequest = vexis::open_bridge_msgs::srv::PlayAudio_Request;
using PlayAudioResponse = vexis::open_bridge_msgs::srv::PlayAudio_Response;
using SpeakRequest = vexis::open_bridge_msgs::srv::Speak_Request;
using SpeakResponse = vexis::open_bridge_msgs::srv::Speak_Response;
using ControlPlaybackRequest = vexis::open_bridge_msgs::srv::ControlPlayback_Request;
using ControlPlaybackResponse = vexis::open_bridge_msgs::srv::ControlPlayback_Response;
using SetSpeakerVolumeRequest = vexis::open_bridge_msgs::srv::SetSpeakerVolume_Request;
using SetSpeakerVolumeResponse = vexis::open_bridge_msgs::srv::SetSpeakerVolume_Response;

using DDSServicePlayAudio = DDSService<vexis::open_bridge_msgs::srv::PlayAudio_RequestPubSubType,
                                       vexis::open_bridge_msgs::srv::PlayAudio_ResponsePubSubType>;
using DDSServiceSpeak = DDSService<vexis::open_bridge_msgs::srv::Speak_RequestPubSubType,
                                   vexis::open_bridge_msgs::srv::Speak_ResponsePubSubType>;
using DDSServiceControlPlayback = DDSService<vexis::open_bridge_msgs::srv::ControlPlayback_RequestPubSubType,
                                             vexis::open_bridge_msgs::srv::ControlPlayback_ResponsePubSubType>;
using DDSServiceSetSpeakerVolume = DDSService<vexis::open_bridge_msgs::srv::SetSpeakerVolume_RequestPubSubType,
                                              vexis::open_bridge_msgs::srv::SetSpeakerVolume_ResponsePubSubType>;

inline constexpr DdsTopicPolicy kMicPcmPolicy{ChannelMode::kSensorMidFreq};
// Raw PCM carries only the four microphone channels. Format is published on mic/raw_info.
inline constexpr DdsTopicPolicy kMicRawPcmPolicy{ChannelMode::kSensorMidFreq};
inline constexpr DdsTopicPolicy kMicRawInfoPolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kMicTextPolicy{ChannelMode::kSensorMidFreq};
inline constexpr DdsTopicPolicy kMicWakePolicy{ChannelMode::kEventLive};
inline constexpr DdsTopicPolicy kMicVadPolicy{ChannelMode::kEventLive};
inline constexpr DdsTopicPolicy kAudioDeviceStatusPolicy{ChannelMode::kStateGlobal};
inline constexpr DdsTopicPolicy kSpeakerStatePolicy{ChannelMode::kEvent};
inline constexpr DdsTopicPolicy kSpeakerVolumePolicy{ChannelMode::kStateGlobal};
// The reliable history retains multiple chunks. Receivers select the active playback ID
// and order by sequence to distinguish current chunks from replays and duplicates.
inline constexpr DdsTopicPolicy kSpeakerPcmPolicy{ChannelMode::kEvent};

}  // namespace open_bridge::comms

#pragma once

#include "open_bridge/audio.hpp"
#include <open_bridge_comms/robot_node.hpp>
#include <atomic>
#include <cstdarg>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

namespace open_bridge::sdk {

struct Audio::Impl : std::enable_shared_from_this<Audio::Impl> {
    using BlockingGuard = void (*)();
    using Node = std::shared_ptr<comms::robot::Node>;
    static std::shared_ptr<Impl> create(Node node,
                                        std::chrono::milliseconds timeout,
                                        BlockingGuard guard = nullptr);
    ~Impl();

    void check_can_block() const;
    void check_playback_connection();
    void shutdown() noexcept;
    AudioStatus status() const;
    std::optional<AudioVadEvent> vad_state() const;
    std::optional<MicRawInfo> mic_raw_info() const;
    AudioResult set_volume(std::uint8_t percent);
    AudioResult control(const PlaybackId& id, std::uint8_t operation);
    PlaybackTask play(std::uint8_t source, const std::string& uri, PlaybackMode mode,
                      const AudioPcmFormat* format = nullptr, std::size_t clip_bytes = 0);
    PlaybackTask speak(float speed, PlaybackMode mode, const char* format, std::va_list args);
    PlaybackTask failed(AudioResult result);
    AudioResult send(const comms::SpeakerPcm& frame);
    void stop_after_pcm_failure(const PlaybackId& id);

    void on_mic_pcm(MicPcmCallback callback);
    void on_mic_raw_pcm(MicPcmCallback callback);
    void on_mic_raw_info(MicRawInfoCallback callback);
    void on_mic_text(MicTextCallback callback);
    void on_vad(VadCallback callback);
    void on_wake(WakeCallback callback);
    void on_status(AudioStatusCallback callback);
    void on_volume(VolumeCallback callback);
    void on_playback_state(PlaybackStateCallback callback);

private:
    struct CallbackQueue;
    enum class CallbackKind { Event, Pcm };
    template<class Callback> struct CallbackSlot {
        Callback callback;
        std::uint64_t generation{};
    };

    Impl(Node node, std::chrono::milliseconds timeout, BlockingGuard guard);
    void connect();
    template<class Client, class Request>
    PlaybackTask start(Client& client, const Request& request, std::chrono::steady_clock::time_point deadline);
    AudioResult control(const PlaybackId& id, std::uint8_t operation, std::chrono::milliseconds timeout);
    void receive_playback(const comms::AudioPlaybackState& wire);
    void fail_playbacks_locked(std::int64_t restart_stamp, bool disconnected = false);
    void receive_status(bool mic, const comms::AudioDeviceStatus& wire);
    void receive_volume(const comms::SpeakerVolume& wire);
    void receive_pcm(const comms::AudioDataStamped& wire);
    void receive_raw_pcm(const comms::AudioDataStamped& wire);
    void receive_raw_info(const comms::AudioInfo& wire);
    void receive_vad(const comms::AudioVadEvent& wire);

    template<class Callback, class Subscription, class Subscribe>
    void set_mic_callback(CallbackSlot<Callback>& slot, Callback callback,
                          Subscription& subscription, Subscribe subscribe);

    template<class Callback, class Value>
    void enqueue(CallbackSlot<Callback> Impl::*slot, Value value,
                 CallbackKind kind = CallbackKind::Event);

    Node node_;
    const std::chrono::milliseconds timeout_;
    const BlockingGuard guard_;
    std::atomic<bool> closing_{false};
    mutable std::mutex mutex_;
    std::mutex mic_subscription_mutex_;
    AudioStatus status_;
    std::optional<AudioVadEvent> vad_state_;
    std::optional<MicRawInfo> mic_raw_info_;
    std::map<PlaybackId, std::weak_ptr<PlaybackTask::Shared>> tracked_;
    std::optional<std::chrono::steady_clock::time_point> disconnected_since_;
    std::deque<PlaybackState> early_;
    CallbackSlot<MicPcmCallback> mic_pcm_cb_;
    CallbackSlot<MicPcmCallback> mic_raw_pcm_cb_;
    CallbackSlot<MicRawInfoCallback> mic_raw_info_cb_;
    CallbackSlot<MicTextCallback> mic_text_cb_;
    CallbackSlot<VadCallback> mic_vad_cb_;
    CallbackSlot<WakeCallback> mic_wake_cb_;
    CallbackSlot<AudioStatusCallback> status_cb_;
    CallbackSlot<VolumeCallback> volume_cb_;
    CallbackSlot<PlaybackStateCallback> playback_cb_;
    std::shared_ptr<CallbackQueue> callbacks_;
    std::thread callback_thread_;

    comms::ChannelPublisher<comms::DDSChannelSpeakerPcm> pcm_out_;
    comms::ServiceClient<comms::DDSServicePlayAudio> play_;
    comms::ServiceClient<comms::DDSServiceSpeak> speak_;
    comms::ServiceClient<comms::DDSServiceControlPlayback> control_;
    comms::ServiceClient<comms::DDSServiceSetSpeakerVolume> set_volume_;
    comms::ChannelSubscriber<comms::DDSChannelMicPcm> mic_pcm_;
    comms::ChannelSubscriber<comms::DDSChannelMicPcm> mic_raw_pcm_;
    comms::ChannelSubscriber<comms::DDSChannelAudioInfo> mic_raw_info_sub_;
    comms::ChannelSubscriber<comms::DDSChannelMicText> mic_text_;
    comms::ChannelSubscriber<comms::DDSChannelAudioVadEvent> mic_vad_;
    comms::ChannelSubscriber<comms::DDSChannelAudioWakeEvent> mic_wake_;
    comms::ChannelSubscriber<comms::DDSChannelAudioDeviceStatus> mic_status_;
    comms::ChannelSubscriber<comms::DDSChannelAudioDeviceStatus> speaker_status_;
    comms::ChannelSubscriber<comms::DDSChannelAudioPlaybackState> playback_state_;
    comms::ChannelSubscriber<comms::DDSChannelSpeakerVolume> volume_state_;
};

}  // namespace open_bridge::sdk

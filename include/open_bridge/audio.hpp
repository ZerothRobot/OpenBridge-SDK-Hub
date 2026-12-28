#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace open_bridge::sdk {

class Robot;
class Audio;
class PcmStream;

using PlaybackId = std::array<std::uint8_t, 16>;

// Normal uses the main track. Mix and Duck share the overlay track.
// Duck lowers the main track while the overlay plays.
enum class PlaybackMode : std::uint8_t { Normal = 0, Mix = 1, Duck = 2 };
enum class AudioDeviceState : std::uint8_t { Disabled, Starting, Ready, Active, Fault, PreRun = 99 };
enum class AudioPlaybackState : std::uint8_t { Preparing = 1, Playing, Paused, Completed, Stopped, Failed };
enum class AudioStatusCode : std::uint32_t {
    Ok, Busy, InvalidArgument, NotFound, Unsupported, IoError, NotReady, RpcTimeout
};

struct AudioDeviceStatus {
    AudioDeviceState state{AudioDeviceState::Disabled};
    bool online{false};
    std::int64_t stamp_ns{0};
    bool received{false};
    std::string message;
};

struct AudioStatus {
    AudioDeviceStatus mic;
    AudioDeviceStatus speaker;
    std::uint8_t volume_percent{0};
    bool volume_received{false};
};

// Playback accepts S16LE PCM at 16 or 24 kHz mono, or 48 kHz stereo.
struct AudioPcmFormat {
    std::uint32_t sample_rate{48000};
    std::uint8_t channels{2};
    std::string sample_format{"S16LE"};
    std::string coding_format{"PCM"};
};

struct MicPcmFrame {
    std::int64_t stamp_ns{0}; // First sample, Unix nanoseconds.
    std::uint32_t sample_rate{16000};
    std::uint8_t channels{1};
    std::vector<std::int16_t> samples; // Interleaved in microphone order for multichannel PCM.
};

struct MicRawInfo {
    std::uint32_t sample_rate{0};
    std::uint8_t channels{0};
    std::string sample_format;
    std::string coding_format;
    std::uint32_t bitrate{0}; // Bits per second.
};

enum class VadState : std::uint8_t { Start = 1, End = 2, Cancel = 3 };

struct AudioVadEvent {
    std::int64_t stamp_ns{0}; // Audio boundary on the mic PCM timeline, Unix nanoseconds.
    VadState state{VadState::Cancel};
};

struct AudioWakeEvent {
    std::int64_t stamp_ns{0}; // Detection time on the robot, Unix nanoseconds.
    std::string keyword;
    std::optional<std::int32_t> angle_deg;
    std::optional<std::int32_t> score; // Raw VTN score, not a probability.
};

struct PlaybackState {
    PlaybackId id{};
    AudioPlaybackState state{AudioPlaybackState::Preparing};
    std::uint64_t position_ms{0};
    AudioStatusCode status{AudioStatusCode::Ok};
    std::int64_t stamp_ns{0};
    std::string message;
};

struct AudioResult {
    AudioStatusCode status{AudioStatusCode::Ok};
    std::string message;

    bool ok() const noexcept { return status == AudioStatusCode::Ok; }
    explicit operator bool() const noexcept { return ok(); }
};

struct AudioOptions {
    std::string topic_namespace;
    std::vector<std::string> interfaces; // Empty uses [dds].interfaces or lo.
    std::string config;
    std::chrono::milliseconds rpc_timeout{3000};
};

class PlaybackTask {
public:
    PlaybackTask() = default;

    bool valid() const noexcept;
    bool ok() const noexcept;
    AudioStatusCode start_status() const noexcept;
    const std::string& start_message() const noexcept;
    PlaybackId id() const noexcept;
    PlaybackState state() const;
    bool done() const;
    PlaybackState wait() const;
    bool wait_for(std::chrono::milliseconds timeout, PlaybackState& out) const;

    AudioResult pause();
    AudioResult resume();
    AudioResult stop();

private:
    friend class Audio;
    friend class PcmStream;
    struct Shared;
    explicit PlaybackTask(std::shared_ptr<Shared> shared);
    AudioResult control(std::uint8_t operation);
    std::shared_ptr<Shared> shared_;
};

class PcmStream {
public:
    PcmStream();
    ~PcmStream();
    PcmStream(PcmStream&&) noexcept;
    PcmStream& operator=(PcmStream&&) noexcept;
    PcmStream(const PcmStream&) = delete;
    PcmStream& operator=(const PcmStream&) = delete;

    bool ok() const noexcept;
    AudioStatusCode start_status() const noexcept;
    const std::string& start_message() const noexcept;
    PlaybackId id() const noexcept;

    // Sample count is the number of interleaved int16_t values, including every channel.
    AudioResult write(const std::int16_t* samples, std::size_t sample_count);
    AudioResult write_bytes(const std::uint8_t* data, std::size_t size);
    PlaybackTask finish();
    AudioResult stop();

    PlaybackState state() const;
    PlaybackState wait() const;
    bool wait_for(std::chrono::milliseconds timeout, PlaybackState& out) const;

private:
    friend class Audio;
    struct Impl;
    PcmStream(PlaybackTask task, const AudioPcmFormat& format, bool clip);
    std::unique_ptr<Impl> impl_;
};

class Audio {
public:
    explicit Audio(const AudioOptions& options = {});
    explicit Audio(Robot& robot);
    Audio(Robot& robot, std::chrono::milliseconds rpc_timeout);
    ~Audio();
    Audio(const Audio&) = delete;
    Audio& operator=(const Audio&) = delete;

    AudioStatus status() const;
    // No value until this client receives its first VAD event.
    std::optional<AudioVadEvent> vad_state() const;
    // No value until this client receives raw microphone format information.
    std::optional<MicRawInfo> mic_raw_info() const;
    std::uint8_t volume() const;
    AudioResult set_volume(std::uint8_t percent);

    // Use a trusted printf format. Pass external UTF-8 text via "%s".
    [[gnu::format(printf, 3, 4)]]
    PlaybackTask speak(float speed, const char* format, ...);
    [[gnu::format(printf, 4, 5)]]
    PlaybackTask speak(float speed, PlaybackMode mode, const char* format, ...);
    PlaybackTask play_file(const std::string& path, PlaybackMode mode = PlaybackMode::Normal);
    PlaybackTask play_url(const std::string& url, PlaybackMode mode = PlaybackMode::Normal);
    PlaybackTask play_pcm(const std::int16_t* samples, std::size_t sample_count,
                          const AudioPcmFormat& format = {}, PlaybackMode mode = PlaybackMode::Normal);
    PlaybackTask play_pcm_bytes(const std::uint8_t* data, std::size_t size,
                                const AudioPcmFormat& format = {}, PlaybackMode mode = PlaybackMode::Normal);
    PcmStream open_pcm_stream(const AudioPcmFormat& format = {}, PlaybackMode mode = PlaybackMode::Normal);

    AudioResult pause(const PlaybackId& id);
    AudioResult resume(const PlaybackId& id);
    AudioResult stop(const PlaybackId& id);

    using MicPcmCallback = std::function<void(const MicPcmFrame&)>;
    using MicRawInfoCallback = std::function<void(const MicRawInfo&)>;
    using MicTextCallback = std::function<void(const std::string&)>;
    using VadCallback = std::function<void(const AudioVadEvent&)>;
    using WakeCallback = std::function<void(const AudioWakeEvent&)>;
    using AudioStatusCallback = std::function<void(const AudioStatus&)>;
    using VolumeCallback = std::function<void(std::uint8_t)>;
    using PlaybackStateCallback = std::function<void(const PlaybackState&)>;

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
    friend class PlaybackTask;
    friend class PcmStream;
    struct Impl;
    std::shared_ptr<Impl> impl_;
};

}  // namespace open_bridge::sdk

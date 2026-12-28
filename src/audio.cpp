#include "detail/audio_impl.hpp"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <utility>
#include <toml/toml.hpp>

namespace open_bridge::sdk {
namespace {

using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr std::size_t kSpeechBytes = 1024;
constexpr auto kStreamLead = 500ms;
constexpr auto kStreamChunk = 20ms;
constexpr auto kClipChunkSpacing = 2ms;
constexpr auto kPcmCleanupTimeout = 300ms;
constexpr std::size_t kEarlyStates = 32;
constexpr std::size_t kEventCallbackCapacity = 64;
constexpr std::size_t kPcmCallbackCapacity = 64;

enum Source : std::uint8_t { File = 1, Url, PcmClip, PcmLive };
enum Operation : std::uint8_t { Pause = 1, Resume, Stop };

bool terminal(AudioPlaybackState state) {
    return state == AudioPlaybackState::Completed || state == AudioPlaybackState::Stopped ||
           state == AudioPlaybackState::Failed;
}

AudioResult missing_task() { return {AudioStatusCode::NotFound, "no playback task"}; }
AudioResult closed_client() { return {AudioStatusCode::NotReady, "audio client closed"}; }

PlaybackState failed_state(const PlaybackId& id, const AudioResult& result) {
    return {id, AudioPlaybackState::Failed, 0, result.status, 0, result.message};
}

const std::string& missing_task_message() noexcept {
    static const std::string message = "no playback task";
    return message;
}

template<class Header>
std::int64_t stamp_ns(const Header& header) {
    return static_cast<std::int64_t>(header.stamp.sec) * 1'000'000'000 + header.stamp.nanosec;
}

std::vector<std::int16_t> decode_s16le(const std::vector<std::uint8_t>& bytes) {
    std::vector<std::int16_t> samples(bytes.size() / 2);
    for (std::size_t i = 0; i < samples.size(); ++i) {
        const auto sample = static_cast<std::int32_t>(bytes[2 * i] | (static_cast<unsigned>(bytes[2 * i + 1]) << 8));
        samples[i] = static_cast<std::int16_t>(sample >= 32768 ? sample - 65536 : sample);
    }
    return samples;
}

template<class Endpoint>
void require_endpoint(const Endpoint& endpoint) {
    if (!endpoint.Ok()) throw std::runtime_error(endpoint.LastError());
}

std::chrono::milliseconds remaining(Clock::time_point deadline) {
    return std::max(0ms, std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()));
}

template<class Client, class Request, class UseReply>
AudioResult rpc(Client& client, const Request& request, Clock::time_point deadline, UseReply use_reply) {
    try {
        const auto match_timeout = remaining(deadline);
        if (match_timeout == 0ms) {
            return {AudioStatusCode::RpcTimeout, "audio service discovery timed out"};
        }
        if (!client.WaitForServer(match_timeout)) {
            const auto error = client.LastError();
            return {AudioStatusCode::RpcTimeout, error.empty() ? "audio service discovery timed out" : error};
        }
        const auto call_timeout = remaining(deadline);
        if (call_timeout == 0ms) return {AudioStatusCode::RpcTimeout, "audio request deadline expired"};
        const auto reply = client.Call(request, call_timeout);
        if (reply) return use_reply(*reply);
        const auto error = client.LastError();
        const auto status = Clock::now() >= deadline ? AudioStatusCode::RpcTimeout : AudioStatusCode::IoError;
        return {status, error.empty() ? "audio service did not reply" : error};
    } catch (const std::exception& error) {
        return {AudioStatusCode::IoError, error.what()};
    }
}

std::shared_ptr<comms::robot::Node> standalone_node(const AudioOptions& options) {
    if (options.rpc_timeout <= 0ms) throw std::invalid_argument("audio RPC timeout must be positive");
    comms::robot::Options endpoint_options;
    endpoint_options.topic_namespace = options.topic_namespace;
    if (!options.interfaces.empty()) {
        endpoint_options.interfaces = options.interfaces;
    } else if (!options.config.empty()) {
        const auto config = toml::parse(options.config);
        if (config.contains("dds")) {
            endpoint_options.interfaces = toml::find_or<std::vector<std::string>>(
                toml::find(config, "dds"), "interfaces", endpoint_options.interfaces);
        }
    }
    if (endpoint_options.interfaces.empty()) endpoint_options.interfaces = {"lo"};
    if (std::any_of(endpoint_options.interfaces.begin(), endpoint_options.interfaces.end(),
                    [](const auto& name) { return name.empty(); })) {
        throw std::invalid_argument("audio DDS interface names must not be empty");
    }
    return std::make_shared<comms::robot::Node>(comms::robot::InitAudio(endpoint_options));
}

}  // namespace

struct PlaybackTask::Shared {
    Shared(std::weak_ptr<Audio::Impl> owner, Audio::Impl::BlockingGuard guard, PlaybackId id, AudioResult start)
        : owner(std::move(owner)), guard(guard), id(id), start(std::move(start)) {
        current.id = id;
        if (!this->start) current = failed_state(id, this->start);
    }

    void update(PlaybackState value) {
        {
            std::lock_guard lock(mutex);
            if (terminal(current.state)) return;
            current = std::move(value);
        }
        changed.notify_all();
    }

    PlaybackState state() const {
        std::lock_guard lock(mutex);
        return current;
    }

    bool wait_until(Clock::time_point deadline, PlaybackState& out) {
        if (guard) guard();
        for (;;) {
            // Callbacks lock Impl before this task. Never invert that order.
            if (auto client = owner.lock()) client->check_playback_connection();
            std::unique_lock lock(mutex);
            if (terminal(current.state)) {
                out = current;
                return true;
            }
            const auto now = Clock::now();
            if (now >= deadline) return false;
            changed.wait_until(lock, std::min(deadline, now + 100ms),
                               [&] { return terminal(current.state); });
        }
    }

    const std::weak_ptr<Audio::Impl> owner;
    const Audio::Impl::BlockingGuard guard;
    const PlaybackId id;
    const AudioResult start;
    const Clock::time_point accepted_at = Clock::now();
    mutable std::mutex mutex;
    std::condition_variable changed;
    PlaybackState current;
};

struct Audio::Impl::CallbackQueue {
    void post(CallbackKind kind, std::function<void()> callback) {
        {
            std::lock_guard lock(mutex);
            if (closed) return;
            const bool is_pcm = kind == CallbackKind::Pcm;
            auto& pending = is_pcm ? pcm : events;
            const auto capacity = is_pcm ? kPcmCallbackCapacity : kEventCallbackCapacity;
            if (pending.size() == capacity) pending.pop_front();
            pending.push_back(std::move(callback));
        }
        changed.notify_one();
    }

    void run() {
        for (;;) {
            std::function<void()> callback;
            {
                std::unique_lock lock(mutex);
                changed.wait(lock, [&] { return closed || !events.empty() || !pcm.empty(); });
                if (closed) return;
                auto& pending = events.empty() ? pcm : events;
                callback = std::move(pending.front());
                pending.pop_front();
            }
            try {
                callback();
            } catch (const std::exception& error) {
                std::fprintf(stderr, "audio SDK callback: %s\n", error.what());
            } catch (...) {
                std::fprintf(stderr, "audio SDK callback: unknown exception\n");
            }
        }
    }

    void close() {
        {
            std::lock_guard lock(mutex);
            closed = true;
            events.clear();
            pcm.clear();
        }
        changed.notify_all();
    }

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::function<void()>> events;
    std::deque<std::function<void()>> pcm;
    bool closed{false};
};

Audio::Impl::Impl(Node node, std::chrono::milliseconds timeout, BlockingGuard guard)
    : node_(std::move(node)), timeout_(timeout), guard_(guard), callbacks_(std::make_shared<CallbackQueue>()) {}

std::shared_ptr<Audio::Impl> Audio::Impl::create(
    Node node, std::chrono::milliseconds timeout, BlockingGuard guard) {
    if (timeout <= 0ms) throw std::invalid_argument("audio RPC timeout must be positive");
    auto impl = std::shared_ptr<Impl>(new Impl(std::move(node), timeout, guard));
    require_endpoint(*impl->node_);
    impl->connect();
    impl->callback_thread_ = std::thread([queue = impl->callbacks_] { queue->run(); });
    return impl;
}

Audio::Impl::~Impl() { shutdown(); }

void Audio::Impl::connect() {
    const auto weak = weak_from_this();
    pcm_out_ = node_->channels.publisher.SpeakerPcmDDS();
    play_ = node_->services.client.PlayAudio();
    speak_ = node_->services.client.Speak();
    control_ = node_->services.client.ControlPlayback();
    set_volume_ = node_->services.client.SetSpeakerVolume();
    const auto& subscriber = node_->channels.subscriber;
    mic_status_ = subscriber.MicStatus([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_status(true, message);
    });
    mic_raw_info_sub_ = subscriber.MicRawInfo([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_raw_info(message);
    });
    mic_vad_ = subscriber.MicVad([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_vad(message);
    });
    speaker_status_ = subscriber.SpeakerStatus([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_status(false, message);
    });
    playback_state_ = subscriber.PlaybackState([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_playback(message);
    });
    volume_state_ = subscriber.VolumeState([weak](const auto& message) {
        if (const auto self = weak.lock()) self->receive_volume(message);
    });
    require_endpoint(pcm_out_);
    require_endpoint(play_);
    require_endpoint(speak_);
    require_endpoint(control_);
    require_endpoint(set_volume_);
    require_endpoint(mic_status_);
    require_endpoint(mic_raw_info_sub_);
    require_endpoint(mic_vad_);
    require_endpoint(speaker_status_);
    require_endpoint(playback_state_);
    require_endpoint(volume_state_);
}

void Audio::Impl::check_can_block() const {
    if (guard_) guard_();
}

void Audio::Impl::shutdown() noexcept {
    if (closing_.exchange(true)) return;
    {
        std::lock_guard lock(mutex_);
        for (const auto& entry : tracked_) {
            if (const auto task = entry.second.lock()) task->update(failed_state(entry.first, closed_client()));
        }
        tracked_.clear();
    }
    callbacks_->close();
    {
        std::lock_guard lock(mic_subscription_mutex_);
        mic_pcm_.Close();
        mic_raw_pcm_.Close();
        mic_text_.Close();
        mic_wake_.Close();
    }
    mic_status_.Close();
    mic_raw_info_sub_.Close();
    mic_vad_.Close();
    speaker_status_.Close();
    playback_state_.Close();
    volume_state_.Close();
    if (callback_thread_.joinable()) {
        if (callback_thread_.get_id() == std::this_thread::get_id()) callback_thread_.detach();
        else callback_thread_.join();
    }
    // In-flight calls hold Impl until they have observed the client closure or received their reply.
}

template<class Callback, class Value>
void Audio::Impl::enqueue(CallbackSlot<Callback> Impl::*member, Value value, CallbackKind kind) {
    // Call with mutex_ held to order snapshots against registration and state changes.
    const auto& slot = this->*member;
    if (closing_ || !slot.callback) return;
    callbacks_->post(kind, [weak = weak_from_this(), member, generation = slot.generation, value = std::move(value)] {
        const auto self = weak.lock();
        if (!self) return;
        Callback callback;
        {
            std::lock_guard lock(self->mutex_);
            const auto& current = self.get()->*member;
            if (self->closing_ || current.generation != generation) return;
            callback = current.callback;
        }
        if (callback) callback(value);
    });
}

void Audio::Impl::receive_playback(const comms::AudioPlaybackState& wire) {
    const auto id = wire.playback_id.uuid;
    PlaybackState state{id, static_cast<AudioPlaybackState>(wire.state), wire.position_ms,
                        static_cast<AudioStatusCode>(wire.status), stamp_ns(wire.header), wire.message};
    std::lock_guard lock(mutex_);
    if (closing_) return;
    disconnected_since_.reset();
    auto tracked = tracked_.find(id);
    if (tracked != tracked_.end()) {
        if (const auto task = tracked->second.lock()) task->update(state);
        if (terminal(state.state) || tracked->second.expired()) tracked_.erase(tracked);
    } else {
        const auto existing = std::find_if(early_.begin(), early_.end(), [&id](const auto& item) { return item.id == id; });
        if (existing == early_.end() || !terminal(existing->state)) {
            if (existing != early_.end()) early_.erase(existing);
            if (early_.size() == kEarlyStates) early_.pop_front();
            early_.push_back(state);
        }
    }
    enqueue(&Impl::playback_cb_, std::move(state));
}

void Audio::Impl::fail_playbacks_locked(std::int64_t restart_stamp, bool disconnected) {
    const auto now = Clock::now();
    for (auto it = tracked_.begin(); it != tracked_.end();) {
        if (const auto task = it->second.lock()) {
            const auto stamp = task->state().stamp_ns;
            // A fast restart can rematch DDS before the first playback state.
            // A retained startup message alone is not proof of a restart.
            const bool restarted = stamp && stamp < restart_stamp;
            const bool missing_first = !stamp && now - task->accepted_at >= timeout_;
            if (!disconnected && !restarted && !missing_first) {
                ++it;
                continue;
            }
            auto state = failed_state(it->first, {AudioStatusCode::NotReady,
                restarted ? "speaker restarted" : disconnected ? "speaker state publisher disconnected"
                                                             : "initial playback state timed out"});
            task->update(state);
            enqueue(&Impl::playback_cb_, std::move(state));
        }
        it = tracked_.erase(it);
    }
}

void Audio::Impl::check_playback_connection() {
    std::lock_guard lock(mutex_);
    if (closing_ || tracked_.empty()) return;
    const auto now = Clock::now();
    if (playback_state_.GetMatchedCount() > 0) {
        disconnected_since_.reset();
    } else if (!disconnected_since_) {
        disconnected_since_ = now;
    }
    fail_playbacks_locked(0, disconnected_since_ && now - *disconnected_since_ >= timeout_);
}

void Audio::Impl::receive_status(bool mic, const comms::AudioDeviceStatus& wire) {
    AudioDeviceStatus status{static_cast<AudioDeviceState>(wire.state), wire.online, stamp_ns(wire.header), true,
                             wire.message};
    std::lock_guard lock(mutex_);
    if (!mic && status.stamp_ns > 0 &&
        (status.state == AudioDeviceState::PreRun || status.state == AudioDeviceState::Starting)) {
        fail_playbacks_locked(status.stamp_ns);
    }
    (mic ? status_.mic : status_.speaker) = std::move(status);
    enqueue(&Impl::status_cb_, status_);
}

void Audio::Impl::receive_volume(const comms::SpeakerVolume& wire) {
    std::lock_guard lock(mutex_);
    status_.volume_percent = wire.data;
    status_.volume_received = true;
    enqueue(&Impl::status_cb_, status_);
    enqueue(&Impl::volume_cb_, wire.data);
}

void Audio::Impl::receive_pcm(const comms::AudioDataStamped& wire) {
    const auto& bytes = wire.audio.data;
    if (bytes.size() % 2 != 0 || bytes.empty()) return;
    MicPcmFrame frame;
    frame.stamp_ns = stamp_ns(wire.header);
    frame.samples = decode_s16le(bytes);
    std::lock_guard lock(mutex_);
    enqueue(&Impl::mic_pcm_cb_, std::move(frame), CallbackKind::Pcm);
}

void Audio::Impl::receive_raw_pcm(const comms::AudioDataStamped& wire) {
    const auto& bytes = wire.audio.data;
    std::lock_guard lock(mutex_);
    if (!mic_raw_pcm_cb_.callback || !mic_raw_info_) return;
    const auto& format = *mic_raw_info_;
    const std::size_t frame_bytes = format.channels * sizeof(std::int16_t);
    if (format.sample_format != "S16LE" || format.coding_format != "PCM" ||
        frame_bytes == 0 || bytes.empty() || bytes.size() % frame_bytes != 0) return;
    MicPcmFrame frame{stamp_ns(wire.header), format.sample_rate, format.channels, decode_s16le(bytes)};
    enqueue(&Impl::mic_raw_pcm_cb_, std::move(frame), CallbackKind::Pcm);
}

void Audio::Impl::receive_raw_info(const comms::AudioInfo& wire) {
    std::lock_guard lock(mutex_);
    mic_raw_info_ = MicRawInfo{wire.sample_rate, wire.channels, wire.sample_format, wire.coding_format, wire.bitrate};
    enqueue(&Impl::mic_raw_info_cb_, *mic_raw_info_);
}

void Audio::Impl::receive_vad(const comms::AudioVadEvent& wire) {
    const auto state = static_cast<VadState>(wire.state);
    if (state != VadState::Start && state != VadState::End && state != VadState::Cancel) return;
    const AudioVadEvent event{stamp_ns(wire.header), state};
    std::lock_guard lock(mutex_);
    vad_state_ = event;
    enqueue(&Impl::mic_vad_cb_, event);
}

template<class Callback, class Subscription, class Subscribe>
void Audio::Impl::set_mic_callback(CallbackSlot<Callback>& slot, Callback callback,
                                   Subscription& subscription, Subscribe subscribe) {
    std::lock_guard subscription_lock(mic_subscription_mutex_);
    if (closing_) return;
    const bool enabled = static_cast<bool>(callback);
    if (enabled && !subscription.Ok()) {
        auto candidate = subscribe();
        require_endpoint(candidate);
        subscription = std::move(candidate);
    }
    {
        std::lock_guard lock(mutex_);
        if (closing_) return;
        ++slot.generation;
        slot.callback = std::move(callback);
    }
    if (!enabled) {
        subscription.Close();
        subscription = {};
    }
}

void Audio::Impl::on_mic_pcm(MicPcmCallback callback) {
    set_mic_callback(mic_pcm_cb_, std::move(callback), mic_pcm_, [this] {
        const auto weak = weak_from_this();
        return node_->channels.subscriber.MicPcmDDS([weak](const auto& message) {
            if (const auto self = weak.lock()) self->receive_pcm(message);
        });
    });
}

void Audio::Impl::on_mic_raw_pcm(MicPcmCallback callback) {
    set_mic_callback(mic_raw_pcm_cb_, std::move(callback), mic_raw_pcm_, [this] {
        const auto weak = weak_from_this();
        return node_->channels.subscriber.MicRawPcmDDS([weak](const auto& message) {
            if (const auto self = weak.lock()) self->receive_raw_pcm(message);
        });
    });
}

void Audio::Impl::on_mic_raw_info(MicRawInfoCallback callback) {
    std::lock_guard lock(mutex_);
    ++mic_raw_info_cb_.generation;
    mic_raw_info_cb_.callback = std::move(callback);
    if (mic_raw_info_) enqueue(&Impl::mic_raw_info_cb_, *mic_raw_info_);
}

std::optional<MicRawInfo> Audio::Impl::mic_raw_info() const {
    std::lock_guard lock(mutex_);
    return mic_raw_info_;
}

void Audio::Impl::on_mic_text(MicTextCallback callback) {
    set_mic_callback(mic_text_cb_, std::move(callback), mic_text_, [this] {
        const auto weak = weak_from_this();
        return node_->channels.subscriber.MicText([weak](const auto& message) {
            if (const auto self = weak.lock()) {
                std::lock_guard lock(self->mutex_);
                self->enqueue(&Impl::mic_text_cb_, message.data);
            }
        });
    });
}

void Audio::Impl::on_vad(VadCallback callback) {
    std::lock_guard lock(mutex_);
    ++mic_vad_cb_.generation;
    mic_vad_cb_.callback = std::move(callback);
}

std::optional<AudioVadEvent> Audio::Impl::vad_state() const {
    std::lock_guard lock(mutex_);
    return vad_state_;
}

void Audio::Impl::on_wake(WakeCallback callback) {
    set_mic_callback(mic_wake_cb_, std::move(callback), mic_wake_, [this] {
        const auto weak = weak_from_this();
        return node_->channels.subscriber.MicWake([weak](const comms::AudioWakeEvent& message) {
            if (const auto self = weak.lock()) {
                AudioWakeEvent event;
                event.stamp_ns = stamp_ns(message.header);
                event.keyword = message.keyword;
                if (message.angle_deg != -1) event.angle_deg = message.angle_deg;
                if (message.score != std::numeric_limits<std::int32_t>::min()) event.score = message.score;
                std::lock_guard lock(self->mutex_);
                self->enqueue(&Impl::mic_wake_cb_, std::move(event));
            }
        });
    });
}

void Audio::Impl::on_status(AudioStatusCallback callback) {
    std::lock_guard lock(mutex_);
    ++status_cb_.generation;
    status_cb_.callback = std::move(callback);
    if (status_.mic.received || status_.speaker.received || status_.volume_received) enqueue(&Impl::status_cb_, status_);
}

void Audio::Impl::on_volume(VolumeCallback callback) {
    std::lock_guard lock(mutex_);
    ++volume_cb_.generation;
    volume_cb_.callback = std::move(callback);
    if (status_.volume_received) enqueue(&Impl::volume_cb_, status_.volume_percent);
}

void Audio::Impl::on_playback_state(PlaybackStateCallback callback) {
    std::lock_guard lock(mutex_);
    ++playback_cb_.generation;
    playback_cb_.callback = std::move(callback);
}

AudioStatus Audio::Impl::status() const {
    std::lock_guard lock(mutex_);
    return status_;
}

AudioResult Audio::Impl::set_volume(std::uint8_t percent) {
    check_can_block();
    if (closing_) return closed_client();
    if (percent > 100) return {AudioStatusCode::InvalidArgument, "volume must be 0..100"};
    comms::SetSpeakerVolumeRequest request;
    request.volume_percent = percent;
    return rpc(set_volume_, request, Clock::now() + timeout_, [](const auto& reply) {
        return AudioResult{reply.success ? AudioStatusCode::Ok : AudioStatusCode::IoError, reply.message};
    });
}

AudioResult Audio::Impl::control(const PlaybackId& id, std::uint8_t operation) {
    check_can_block();
    return control(id, operation, timeout_);
}

AudioResult Audio::Impl::control(const PlaybackId& id, std::uint8_t operation,
                                  std::chrono::milliseconds timeout) {
    if (closing_) return closed_client();
    if (id == PlaybackId{}) return missing_task();
    comms::ControlPlaybackRequest request;
    request.playback_id.uuid = id;
    request.operation = operation;
    return rpc(control_, request, Clock::now() + timeout, [](const auto& reply) {
        return AudioResult{static_cast<AudioStatusCode>(reply.status), reply.message};
    });
}

PlaybackTask Audio::Impl::failed(AudioResult result) {
    return PlaybackTask(std::make_shared<PlaybackTask::Shared>(weak_from_this(), guard_, PlaybackId{}, std::move(result)));
}

PlaybackTask Audio::Impl::play(std::uint8_t source, const std::string& uri, PlaybackMode mode,
                              const AudioPcmFormat* format, std::size_t clip_bytes) {
    check_can_block();
    if (closing_) return failed(closed_client());
    if (mode > PlaybackMode::Duck) return failed({AudioStatusCode::InvalidArgument, "invalid playback mode"});
    const auto deadline = Clock::now() + timeout_;
    comms::PlayAudioRequest request;
    request.source = source;
    request.playback_mode = static_cast<std::uint8_t>(mode);
    request.uri = uri;
    if (format) {
        const bool mono = format->channels == 1 && (format->sample_rate == 16000 || format->sample_rate == 24000);
        const bool stereo = format->channels == 2 && format->sample_rate == 48000;
        if ((!mono && !stereo) || format->sample_format != "S16LE" ||
            (!format->coding_format.empty() && format->coding_format != "PCM")) {
            return failed({AudioStatusCode::Unsupported, "expected S16LE PCM at 16/24 kHz mono or 48 kHz stereo"});
        }
        const auto frame_bytes = format->channels * sizeof(std::int16_t);
        if (clip_bytes % frame_bytes || clip_bytes > 60 * frame_bytes * format->sample_rate) {
            return failed({AudioStatusCode::InvalidArgument, "PCM clip must be frame-aligned and at most 60 seconds"});
        }
        request.pcm_format.sample_rate = format->sample_rate;
        request.pcm_format.channels = format->channels;
        request.pcm_format.sample_format = format->sample_format;
        request.pcm_format.coding_format = format->coding_format;
        while (!closing_ && remaining(deadline) > 0ms && pcm_out_.GetMatchedCount() == 0) {
            std::this_thread::sleep_for(10ms);
        }
        if (closing_) return failed(closed_client());
        if (pcm_out_.GetMatchedCount() == 0) {
            return failed({AudioStatusCode::RpcTimeout, "speaker PCM subscriber discovery timed out"});
        }
    }

    return start(play_, request, deadline);
}

PlaybackTask Audio::Impl::speak(float speed, PlaybackMode mode, const char* format, std::va_list args) {
    check_can_block();
    if (closing_) return failed(closed_client());
    if (mode > PlaybackMode::Duck) return failed({AudioStatusCode::InvalidArgument, "invalid playback mode"});
    if (!std::isfinite(speed) || speed < 0.5f || speed > 2.0f) {
        return failed({AudioStatusCode::InvalidArgument, "speech speed must be 0.5..2.0"});
    }
    if (!format) return failed({AudioStatusCode::InvalidArgument, "speech format is null"});
    char text[kSpeechBytes + 1];
    const int count = std::vsnprintf(text, sizeof(text), format, args);
    if (count <= 0 || static_cast<std::size_t>(count) > kSpeechBytes) {
        return failed({AudioStatusCode::InvalidArgument, "formatted speech must be 1..1024 bytes"});
    }
    comms::SpeakRequest request;
    request.speed = speed;
    request.playback_mode = static_cast<std::uint8_t>(mode);
    request.text.assign(text, count);
    if (request.text.find('\0') != std::string::npos ||
        request.text.find_first_not_of(" \t\r\n\f\v") == std::string::npos) {
        return failed({AudioStatusCode::InvalidArgument, "speech is blank or contains NUL"});
    }
    return start(speak_, request, Clock::now() + timeout_);
}

template<class Client, class Request>
PlaybackTask Audio::Impl::start(Client& client, const Request& request, Clock::time_point deadline) {
    PlaybackId id{};
    auto result = rpc(client, request, deadline, [&](const auto& reply) {
        id = reply.playback_id.uuid;
        return AudioResult{static_cast<AudioStatusCode>(reply.status), reply.message};
    });
    if (!result) return failed(std::move(result));
    if (id == PlaybackId{}) return failed({AudioStatusCode::IoError, "audio service returned an empty playback ID"});

    auto task = std::make_shared<PlaybackTask::Shared>(weak_from_this(), guard_, id, std::move(result));
    std::lock_guard lock(mutex_);
    if (closing_) {
        task->update(failed_state(id, closed_client()));
    } else {
        disconnected_since_.reset();
        const auto early = std::find_if(early_.begin(), early_.end(), [&id](const auto& item) { return item.id == id; });
        if (early != early_.end()) {
            task->update(std::move(*early));
            early_.erase(early);
        }
        for (auto it = tracked_.begin(); it != tracked_.end();) {
            if (it->second.expired()) it = tracked_.erase(it);
            else ++it;
        }
        if (!terminal(task->state().state)) tracked_.emplace(id, task);
    }
    return PlaybackTask(std::move(task));
}

AudioResult Audio::Impl::send(const comms::SpeakerPcm& frame) {
    if (closing_) return closed_client();
    try {
        if (!pcm_out_.Write(frame)) return {AudioStatusCode::IoError, "speaker PCM DDS write failed"};
    } catch (const std::exception& error) {
        return {AudioStatusCode::IoError, error.what()};
    }
    return {};
}

void Audio::Impl::stop_after_pcm_failure(const PlaybackId& id) {
    if (!closing_ && pcm_out_.GetMatchedCount() > 0) {
        control(id, Stop, std::min(timeout_, kPcmCleanupTimeout));
    }
}

PlaybackTask::PlaybackTask(std::shared_ptr<Shared> shared) : shared_(std::move(shared)) {}
bool PlaybackTask::valid() const noexcept { return shared_ && shared_->id != PlaybackId{}; }
bool PlaybackTask::ok() const noexcept { return shared_ && shared_->start.ok(); }
AudioStatusCode PlaybackTask::start_status() const noexcept {
    return shared_ ? shared_->start.status : AudioStatusCode::NotFound;
}
const std::string& PlaybackTask::start_message() const noexcept {
    return shared_ ? shared_->start.message : missing_task_message();
}
PlaybackId PlaybackTask::id() const noexcept { return shared_ ? shared_->id : PlaybackId{}; }
PlaybackState PlaybackTask::state() const {
    if (!shared_) return failed_state({}, missing_task());
    if (auto client = shared_->owner.lock()) client->check_playback_connection();
    return shared_->state();
}
bool PlaybackTask::done() const { return terminal(state().state); }

PlaybackState PlaybackTask::wait() const {
    if (!shared_) return failed_state({}, missing_task());
    PlaybackState out;
    shared_->wait_until(Clock::time_point::max(), out);
    return out;
}

bool PlaybackTask::wait_for(std::chrono::milliseconds timeout, PlaybackState& out) const {
    if (!shared_) {
        out = failed_state({}, missing_task());
        return true;
    }
    const auto now = Clock::now();
    const auto max_wait = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::time_point::max() - now);
    return shared_->wait_until(now + std::clamp(timeout, 0ms, max_wait), out);
}

AudioResult PlaybackTask::control(std::uint8_t operation) {
    if (!ok()) return {start_status(), start_message()};
    const auto owner = shared_->owner.lock();
    return owner ? owner->control(shared_->id, operation) : closed_client();
}
AudioResult PlaybackTask::pause() { return control(Pause); }
AudioResult PlaybackTask::resume() { return control(Resume); }
AudioResult PlaybackTask::stop() { return control(Stop); }

struct PcmStream::Impl {
    Impl(PlaybackTask task, const AudioPcmFormat& format, bool clip)
        : task(std::move(task)), clip(clip), frame_bytes(format.channels * sizeof(std::int16_t)),
          bytes_per_second(format.sample_rate * frame_bytes) {}

    AudioResult readiness() const {
        if (!task.ok()) return {task.start_status(), task.start_message()};
        const auto state = task.state();
        if (state.state == AudioPlaybackState::Failed) return {state.status, state.message};
        if (terminal(state.state) || stop_requested) return {AudioStatusCode::NotReady, "playback is ending"};
        return {};
    }

    AudioResult send(const std::uint8_t* bytes, std::size_t size, bool eos = false) {
        if (auto ready = readiness(); !ready) return ready;
        const auto owner = task.shared_->owner.lock();
        if (!owner) return closed_client();
        if (!eos) {
            const auto due = clip ? next : next - kStreamLead;
            if (due > Clock::now()) {
                auto& shared = *task.shared_;
                std::unique_lock lock(shared.mutex);
                shared.changed.wait_until(lock, due, [&] { return terminal(shared.current.state) || stop_requested; });
            }
            if (auto ready = readiness(); !ready) return ready;
        }

        comms::SpeakerPcm frame;
        frame.playback_id.uuid = task.id();
        frame.sequence_number = sequence;
        frame.end_of_stream = eos;
        if (size != 0) frame.data.assign(bytes, bytes + size);
        auto result = owner->send(frame);
        if (!result) {
            task.shared_->update(failed_state(task.id(), result));
            owner->stop_after_pcm_failure(task.id());
            return result;
        }
        ++sequence;
        const auto now = Clock::now();
        const auto duration = std::chrono::nanoseconds(size * 1'000'000'000ULL / bytes_per_second);
        next = clip ? now + kClipChunkSpacing : std::max(next, now) + duration;
        return {};
    }

    PlaybackTask task;
    const bool clip;
    const std::size_t frame_bytes;
    const std::size_t bytes_per_second;
    std::mutex writer;
    std::atomic<bool> stop_requested{false};
    Clock::time_point next{};
    std::uint32_t sequence{};
    bool finished{false};
};

PcmStream::PcmStream() = default;
PcmStream::~PcmStream() = default;
PcmStream::PcmStream(PcmStream&&) noexcept = default;
PcmStream& PcmStream::operator=(PcmStream&&) noexcept = default;
PcmStream::PcmStream(PlaybackTask task, const AudioPcmFormat& format, bool clip)
    : impl_(std::make_unique<Impl>(std::move(task), format, clip)) {}
bool PcmStream::ok() const noexcept { return impl_ && impl_->task.ok(); }
AudioStatusCode PcmStream::start_status() const noexcept {
    return impl_ ? impl_->task.start_status() : AudioStatusCode::NotFound;
}
const std::string& PcmStream::start_message() const noexcept {
    return impl_ ? impl_->task.start_message() : missing_task_message();
}
PlaybackId PcmStream::id() const noexcept { return impl_ ? impl_->task.id() : PlaybackId{}; }

AudioResult PcmStream::write(const std::int16_t* samples, std::size_t sample_count) {
    if (sample_count > std::numeric_limits<std::size_t>::max() / sizeof(*samples)) {
        return {AudioStatusCode::InvalidArgument, "PCM sample count is too large"};
    }
    return write_bytes(reinterpret_cast<const std::uint8_t*>(samples), sample_count * sizeof(*samples));
}

AudioResult PcmStream::write_bytes(const std::uint8_t* data, std::size_t size) {
    if (!impl_) return missing_task();
    if (impl_->task.shared_->guard) impl_->task.shared_->guard();
    std::lock_guard lock(impl_->writer);
    if (impl_->finished) return {AudioStatusCode::NotReady, "speaker PCM stream has ended"};
    if (auto ready = impl_->readiness(); !ready) return ready;
    if ((size && !data) || size % impl_->frame_bytes) {
        return {AudioStatusCode::InvalidArgument, "speaker PCM must be frame-aligned"};
    }
    const auto chunk = impl_->clip ? comms::kAudioPcmMaxBytes
                                  : impl_->bytes_per_second * kStreamChunk.count() / 1000;
    for (std::size_t offset = 0; offset < size;) {
        const auto count = std::min(chunk, size - offset);
        if (auto result = impl_->send(data + offset, count); !result) return result;
        offset += count;
    }
    return {};
}

PlaybackTask PcmStream::finish() {
    if (!impl_) return {};
    if (impl_->task.shared_->guard) impl_->task.shared_->guard();
    std::lock_guard lock(impl_->writer);
    if (!impl_->finished) {
        const auto result = impl_->send(nullptr, 0, true);
        if (!result && impl_->task.ok() && !impl_->stop_requested) {
            impl_->task.shared_->update(failed_state(impl_->task.id(), result));
        }
        impl_->finished = true;
    }
    return impl_->task;
}

AudioResult PcmStream::stop() {
    if (!impl_) return missing_task();
    if (impl_->task.ok()) {
        auto& shared = *impl_->task.shared_;
        if (shared.guard) shared.guard();
        {
            std::lock_guard lock(shared.mutex);
            impl_->stop_requested = true;
        }
        shared.changed.notify_all();
    }
    return impl_->task.stop();
}

PlaybackState PcmStream::state() const { return impl_ ? impl_->task.state() : PlaybackTask{}.state(); }
PlaybackState PcmStream::wait() const { return impl_ ? impl_->task.wait() : PlaybackTask{}.wait(); }
bool PcmStream::wait_for(std::chrono::milliseconds timeout, PlaybackState& out) const {
    return impl_ ? impl_->task.wait_for(timeout, out) : PlaybackTask{}.wait_for(timeout, out);
}

Audio::Audio(const AudioOptions& options) : impl_(Impl::create(standalone_node(options), options.rpc_timeout)) {}
Audio::~Audio() { impl_->shutdown(); }
AudioStatus Audio::status() const { return impl_->status(); }
std::uint8_t Audio::volume() const { return status().volume_percent; }
AudioResult Audio::set_volume(std::uint8_t percent) { return impl_->set_volume(percent); }

PlaybackTask Audio::speak(float speed, const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    auto task = impl_->speak(speed, PlaybackMode::Normal, format, args);
    va_end(args);
    return task;
}

PlaybackTask Audio::speak(float speed, PlaybackMode mode, const char* format, ...) {
    std::va_list args;
    va_start(args, format);
    auto task = impl_->speak(speed, mode, format, args);
    va_end(args);
    return task;
}

PlaybackTask Audio::play_file(const std::string& path, PlaybackMode mode) { return impl_->play(File, path, mode); }
PlaybackTask Audio::play_url(const std::string& url, PlaybackMode mode) { return impl_->play(Url, url, mode); }

PlaybackTask Audio::play_pcm(const std::int16_t* samples, std::size_t sample_count,
                             const AudioPcmFormat& format, PlaybackMode mode) {
    if (sample_count > std::numeric_limits<std::size_t>::max() / sizeof(*samples)) {
        return impl_->failed({AudioStatusCode::InvalidArgument, "PCM sample count is too large"});
    }
    return play_pcm_bytes(reinterpret_cast<const std::uint8_t*>(samples), sample_count * sizeof(*samples), format, mode);
}

PlaybackTask Audio::play_pcm_bytes(const std::uint8_t* data, std::size_t size,
                                   const AudioPcmFormat& format, PlaybackMode mode) {
    if (!data || !size) return impl_->failed({AudioStatusCode::InvalidArgument, "PCM clip is empty"});
    PcmStream session(impl_->play(PcmClip, {}, mode, &format, size), format, true);
    if (auto result = session.write_bytes(data, size); !result) return session.impl_->task;
    return session.finish();
}

PcmStream Audio::open_pcm_stream(const AudioPcmFormat& format, PlaybackMode mode) {
    return PcmStream(impl_->play(PcmLive, {}, mode, &format), format, false);
}

AudioResult Audio::pause(const PlaybackId& id) { return impl_->control(id, Pause); }
AudioResult Audio::resume(const PlaybackId& id) { return impl_->control(id, Resume); }
AudioResult Audio::stop(const PlaybackId& id) { return impl_->control(id, Stop); }

void Audio::on_mic_pcm(MicPcmCallback callback) { impl_->on_mic_pcm(std::move(callback)); }
void Audio::on_mic_raw_pcm(MicPcmCallback callback) { impl_->on_mic_raw_pcm(std::move(callback)); }
void Audio::on_mic_raw_info(MicRawInfoCallback callback) { impl_->on_mic_raw_info(std::move(callback)); }
std::optional<MicRawInfo> Audio::mic_raw_info() const { return impl_->mic_raw_info(); }
void Audio::on_mic_text(MicTextCallback callback) { impl_->on_mic_text(std::move(callback)); }
std::optional<AudioVadEvent> Audio::vad_state() const { return impl_->vad_state(); }
void Audio::on_vad(VadCallback callback) { impl_->on_vad(std::move(callback)); }
void Audio::on_wake(WakeCallback callback) { impl_->on_wake(std::move(callback)); }
void Audio::on_status(AudioStatusCallback callback) { impl_->on_status(std::move(callback)); }
void Audio::on_volume(VolumeCallback callback) { impl_->on_volume(std::move(callback)); }
void Audio::on_playback_state(PlaybackStateCallback callback) { impl_->on_playback_state(std::move(callback)); }

}  // namespace open_bridge::sdk

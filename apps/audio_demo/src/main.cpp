#include <open_bridge/audio.hpp>

#include "wav_recording.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <charconv>
#include <condition_variable>
#include <csignal>
#include <iostream>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

namespace sdk = open_bridge::sdk;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr auto kUsage =
    "audio_demo [status | wake | asr | record | speak TEXT | play URL | volume 0..100]\n"
    "           [--config FILE] [--interface NIC] [--namespace NAME]\n"
    "无子命令时，唤醒后录音 10 秒并回放。record 直接录放一次。wake、asr 仅监听事件。";
constexpr auto kRecordDuration = 10s;
constexpr auto kSampleRate = 16'000;
constexpr std::size_t kRecordSamples = kRecordDuration.count() * kSampleRate;
constexpr std::int64_t kSampleNs = 1'000'000'000 / kSampleRate;
static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> stop_requested{false};

void request_stop(int) { stop_requested.store(true, std::memory_order_relaxed); }

sdk::PlaybackTask play_recording(sdk::Audio& audio, const audio_demo::WavRecording& recording) {
    const auto mono = recording.read_samples();
    return audio.play_pcm(mono.data(), mono.size(), {kSampleRate, 1});
}

void wait_playback(sdk::PlaybackTask task, std::chrono::seconds timeout = 0s) {
    if (!task.ok()) throw std::runtime_error("播放请求失败 " + task.start_message());
    const auto deadline = Clock::now() + timeout;
    sdk::PlaybackState result;
    while (!stop_requested && (timeout == 0s || Clock::now() < deadline)) {
        if (!task.wait_for(100ms, result)) continue;
        if (result.state != sdk::AudioPlaybackState::Completed)
            throw std::runtime_error("播放未完成 " + result.message);
        std::cout << "[播放] 完成 " << result.position_ms << " ms\n";
        return;
    }
    task.stop();
    if (!stop_requested) throw std::runtime_error("等待播放完成超时");
}

void show_status(const sdk::Audio& audio) {
    const auto deadline = Clock::now() + 3s;
    auto state = audio.status();
    while (!stop_requested && Clock::now() < deadline &&
           !(state.mic.received && state.speaker.received && state.volume_received)) {
        std::this_thread::sleep_for(50ms);
        state = audio.status();
    }
    const auto device = [](const char* name, const sdk::AudioDeviceStatus& d) {
        std::cout << name << " ";
        if (!d.received) std::cout << "未收到状态";
        else {
            std::cout << (d.online ? "在线 " : "离线 ");
            switch (d.state) {
                case sdk::AudioDeviceState::Disabled: std::cout << "已关闭"; break;
                case sdk::AudioDeviceState::Starting: std::cout << "启动中"; break;
                case sdk::AudioDeviceState::Ready: std::cout << "就绪"; break;
                case sdk::AudioDeviceState::Active: std::cout << "工作中"; break;
                case sdk::AudioDeviceState::Fault: std::cout << "异常"; break;
                case sdk::AudioDeviceState::PreRun: std::cout << "自检中"; break;
                default: std::cout << "未知";
            }
            if (!d.message.empty()) std::cout << " " << d.message;
        }
        std::cout << '\n';
    };
    device("麦克风", state.mic);
    device("扬声器", state.speaker);
    std::cout << "音量 " << (state.volume_received ? std::to_string(state.volume_percent) + "%" : "未收到") << '\n';
    if (!stop_requested && !state.mic.received && !state.speaker.received && !state.volume_received)
        throw std::runtime_error("未收到 Audio 状态，请检查服务和网卡");
}

class Demo {
public:
    explicit Demo(const sdk::AudioOptions& options) : audio_(options) {}

    void listen(std::string_view command) {
        const bool legacy = command.empty();
        const bool once = command == "record";
        if (legacy || command == "asr") {
            audio_.on_mic_text([this](const auto& text) { print("[听写] " + text); });
            audio_.on_vad([this](const auto& event) {
                switch (event.state) {
                    case sdk::VadState::Start: print("[VAD] 开始说话"); break;
                    case sdk::VadState::End: print("[VAD] 说话结束"); break;
                    case sdk::VadState::Cancel: print("[VAD] 本次语音取消"); break;
                }
            });
        }
        if (legacy || once)
            audio_.on_mic_pcm([this](const auto& frame) { record_pcm(frame); });
        if (legacy || command == "wake") {
            audio_.on_wake([this, legacy](const auto& event) {
                const auto angle = event.angle_deg && *event.angle_deg >= 0 && *event.angle_deg < 360
                    ? std::to_string(*event.angle_deg) + "°" : "—";
                const auto score = event.score && *event.score >= -127 && *event.score <= 0
                    ? std::to_string(*event.score) : "—";
                print("[唤醒] " + (event.keyword.empty() ? "已检测到唤醒词" : event.keyword)
                      + " · 方位 " + angle + " · 置信分 " + score);
                if (legacy && start_recording(event.stamp_ns)) print("[录音] 开始录音 10 秒");
            });
        }
        if (once) {
            start_recording(0);
            print("[录音] 等待 16 kHz 单声道 PCM，录满 10 秒后回放一次。");
        } else if (legacy) {
            print("请说已配置的唤醒词（默认“你好小桥”），随后录音 10 秒并回放。Ctrl+C 退出。");
        } else {
            print(command == "asr" ? "听写需开启 publish_text，显示语音边界还需 publish_pcm。Ctrl+C 退出。"
                                   : "仅监听唤醒事件，需开启 publish_wake。Ctrl+C 退出。");
            while (!stop_requested) std::this_thread::sleep_for(100ms);
            return;
        }

        while (!stop_requested) {
            try {
                auto samples = wait_for_recording();
                if (samples.empty()) continue;
                play(samples);
                if (once) return;
            } catch (const std::exception& error) {
                if (once) throw;
                print(std::string("[录放失败] ") + error.what());
            }
            {
                std::lock_guard lock(mutex_);
                playing_ = false;
            }
            if (!stop_requested) print("等待下一次唤醒。");
        }
    }

private:
    struct Recording {
        std::int64_t wake_ns;
        Clock::time_point deadline;
        std::vector<std::int16_t> samples;
    };

    void print(std::string_view message) {
        std::lock_guard lock(output_mutex_);
        std::cout << message << std::endl;
    }

    bool start_recording(std::int64_t wake_ns) {
        std::lock_guard lock(mutex_);
        if (recording_ || playing_) return false;

        Recording recording{wake_ns, Clock::now() + kRecordDuration + 2s, {}};
        recording.samples.reserve(kRecordSamples);
        recording_ = std::move(recording);
        return true;
    }

    void record_pcm(const sdk::MicPcmFrame& frame) {
        if (frame.sample_rate != kSampleRate || frame.channels != 1 || frame.samples.empty()) return;

        std::lock_guard lock(mutex_);
        if (!recording_) return;

        // PCM and wake events arrive on separate DDS topics. Skip any samples before the wake.
        const auto before_wake_ns = std::max<std::int64_t>(0, recording_->wake_ns - frame.stamp_ns);
        const auto first = static_cast<std::size_t>((before_wake_ns + kSampleNs - 1) / kSampleNs);
        auto& samples = recording_->samples;
        if (first >= frame.samples.size() || samples.size() == kRecordSamples) return;
        const auto count = std::min(kRecordSamples - samples.size(), frame.samples.size() - first);
        samples.insert(samples.end(), frame.samples.begin() + first, frame.samples.begin() + first + count);
        if (samples.size() == kRecordSamples) ready_.notify_one();
    }

    std::vector<std::int16_t> wait_for_recording() {
        std::unique_lock lock(mutex_);
        ready_.wait_for(lock, 100ms, [this] {
            return stop_requested || (recording_ && recording_->samples.size() == kRecordSamples);
        });
        if (stop_requested || !recording_) return {};
        if (recording_->samples.size() == kRecordSamples) {
            auto samples = std::move(recording_->samples);
            recording_.reset();
            playing_ = true;
            return samples;
        }
        if (Clock::now() >= recording_->deadline) {
            recording_.reset();
            throw std::runtime_error("未收到足够的 PCM，请检查麦克风和 publish_pcm 开关");
        }
        return {};
    }

    void play(const std::vector<std::int16_t>& samples) {
        const audio_demo::WavRecording recording(samples);
        const auto [min_sample, max_sample] = std::minmax_element(samples.begin(), samples.end());
        const auto peak = std::max(-static_cast<int>(*min_sample), static_cast<int>(*max_sample));
        print("[录音] 已录 10 秒，峰值 " + std::to_string(peak) + "/32768 · " + recording.path());
        auto playback = play_recording(audio_, recording);
        wait_playback(std::move(playback), 20s);
    }

    std::mutex output_mutex_;
    std::mutex mutex_;
    std::condition_variable ready_;
    std::optional<Recording> recording_;
    bool playing_{false};
    sdk::Audio audio_;
};

}  // namespace

int main(int argc, char* argv[]) {
    try {
        sdk::AudioOptions options;
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) {
            const std::string_view key(argv[i]);
            if (key == "--help" || key == "-h") {
                std::cout << kUsage << '\n';
                return 0;
            }
            if (key.substr(0, 2) != "--") {
                args.emplace_back(key);
                continue;
            }
            if (i + 1 >= argc) throw std::invalid_argument("缺少参数 " + std::string(key));
            const std::string value(argv[++i]);
            if (value.empty()) throw std::invalid_argument("空参数 " + std::string(key));
            if (key == "--config") options.config = value;
            else if (key == "--interface") options.interfaces.push_back(value);
            else if (key == "--namespace") options.topic_namespace = value;
            else throw std::invalid_argument("未知参数 " + std::string(key));
        }

        std::signal(SIGINT, request_stop);
        std::signal(SIGTERM, request_stop);
        if (args.empty() || (args.size() == 1 && (args[0] == "wake" || args[0] == "asr" || args[0] == "record"))) {
            Demo(options).listen(args.empty() ? "" : args[0]);
        } else if (args.size() == 1 && args[0] == "status") {
            show_status(sdk::Audio(options));
        } else if (args.size() == 2 && args[0] == "volume") {
            unsigned percent{};
            const char* end = args[1].data() + args[1].size();
            const auto parsed = std::from_chars(args[1].data(), end, percent);
            if (parsed.ec != std::errc{} || parsed.ptr != end || percent > 100)
                throw std::invalid_argument("音量必须是 0 到 100 的整数");
            sdk::Audio audio(options);
            const auto result = audio.set_volume(static_cast<std::uint8_t>(percent));
            if (!result.ok()) throw std::runtime_error("音量设置失败 " + result.message);
            std::cout << "音量已设为 " << percent << "%\n";
        } else if (args.size() == 2 && !args[1].empty() && (args[0] == "speak" || args[0] == "play")) {
            sdk::Audio audio(options);
            if (args[0] == "speak") wait_playback(audio.speak(1.f, "%s", args[1].c_str()), 65s);
            else wait_playback(audio.play_url(args[1]));
        } else {
            std::cerr << kUsage << '\n';
            return 2;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "audio_demo " << error.what() << '\n';
        return 1;
    }
}

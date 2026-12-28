#include <open_bridge/audio.hpp>

#include <array>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>
#include <thread>

namespace {
using namespace open_bridge::sdk;
using namespace std::chrono_literals;

void completed(const char* name, PlaybackTask task) {
    if (!task.ok()) throw std::runtime_error(task.start_message());
    PlaybackState result;
    if (!task.wait_for(65s, result)) {
        task.stop();
        throw std::runtime_error("播放超时");
    }
    if (result.state != AudioPlaybackState::Completed)
        throw std::runtime_error(std::string(name) + " 未播完 " + result.message);
    std::cout << name << " 完成 " << result.position_ms << " ms" << std::endl;
}

// One stream per utterance. A voice client can supply each chunk from its network worker.
void stream_voice(Audio& audio, const char* path, std::uint32_t rate, PlaybackMode mode) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error(std::string("无法读取 ") + path);
    auto stream = audio.open_pcm_stream({rate, 1}, mode);
    if (!stream.ok()) throw std::runtime_error(stream.start_message());
    std::array<std::int16_t, 480> chunk{};
    const auto bytes = rate / 50 * sizeof(std::int16_t); // 20 ms mono
    while (file.read(reinterpret_cast<char*>(chunk.data()), bytes) || file.gcount()) {
        const auto result = stream.write_bytes(reinterpret_cast<const std::uint8_t*>(chunk.data()), file.gcount());
        if (!result) {
            stream.stop();
            throw std::runtime_error(result.message);
        }
    }
    if (!file.eof()) {
        stream.stop();
        throw std::runtime_error("PCM 读取失败");
    }
    completed(path, stream.finish());
}
}  // namespace

int main(int argc, char** argv) {
    constexpr auto usage = "audio_mix_demo MUSIC_URL [mono16k.pcm mono24k.pcm]\n";
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        std::cout << usage;
        return 0;
    }
    if (argc != 2 && argc != 4) {
        std::cerr << usage;
        return 2;
    }
    try {
        Audio audio;
        auto music = audio.play_url(argv[1]);
        if (!music.ok()) throw std::runtime_error(music.start_message());
        try {
            const auto deadline = std::chrono::steady_clock::now() + 8s;
            while (music.state().state != AudioPlaybackState::Playing) {
                if (music.done() || std::chrono::steady_clock::now() >= deadline)
                    throw std::runtime_error("音乐未开始播放 " + music.state().message);
                std::this_thread::sleep_for(20ms);
            }
            std::this_thread::sleep_for(1500ms);
            completed("Duck TTS", audio.speak(1.f, PlaybackMode::Duck, "您好"));
            if (argc == 4) {
                std::this_thread::sleep_for(1s);
                stream_voice(audio, argv[2], 16000, PlaybackMode::Mix);
                std::this_thread::sleep_for(1s);
                stream_voice(audio, argv[3], 24000, PlaybackMode::Duck);
            }
            if (music.state().state != AudioPlaybackState::Playing)
                throw std::runtime_error("背景音乐已结束或中断，请使用更长的音乐");
            completed("Normal URL", music);
        } catch (...) {
            if (!music.done()) music.stop();
            throw;
        }
    } catch (const std::exception& error) {
        std::cerr << "audio_mix_demo " << error.what() << '\n';
        return 1;
    }
}

#include "wav_recording.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace audio_demo {
namespace {

constexpr std::uint32_t kSampleRate = 16000;
constexpr std::uint32_t kHeaderSize = 44;

void write_u16(std::ostream& out, std::uint16_t value) {
    out.put(static_cast<char>(value & 0xff));
    out.put(static_cast<char>(value >> 8));
}

void write_u32(std::ostream& out, std::uint32_t value) {
    write_u16(out, static_cast<std::uint16_t>(value));
    write_u16(out, static_cast<std::uint16_t>(value >> 16));
}

void write_header(std::ostream& file, std::uint32_t data_bytes) {
    file.write("RIFF", 4);
    write_u32(file, kHeaderSize - 8 + data_bytes);
    file.write("WAVEfmt ", 8);
    write_u32(file, 16);
    write_u16(file, 1);
    write_u16(file, 1);
    write_u32(file, kSampleRate);
    write_u32(file, kSampleRate * 2);
    write_u16(file, 2);
    write_u16(file, 16);
    file.write("data", 4);
    write_u32(file, data_bytes);
}

}  // namespace

WavRecording::WavRecording(const std::vector<std::int16_t>& samples)
    : path_((std::filesystem::temp_directory_path() / "open-bridge-audio-XXXXXX.wav").string()),
      sample_count_(samples.size()) {
    constexpr auto max_data_bytes = std::numeric_limits<std::uint32_t>::max() - (kHeaderSize - 8);
    if (samples.size() > max_data_bytes / 2) throw std::runtime_error("录音超过 WAV 文件容量");

    const int fd = ::mkstemps(path_.data(), 4);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "无法创建临时录音");
    ::close(fd);
    try {
        std::ofstream file(path_, std::ios::binary);
        write_header(file, static_cast<std::uint32_t>(samples.size() * 2));
        for (const auto sample : samples) write_u16(file, static_cast<std::uint16_t>(sample));
        file.close();
        if (!file) throw std::runtime_error("保存 WAV 录音失败 " + path_);
    } catch (...) {
        std::remove(path_.c_str());
        throw;
    }
}

WavRecording::~WavRecording() { std::remove(path_.c_str()); }

std::vector<std::int16_t> WavRecording::read_samples() const {
    std::ifstream file(path_, std::ios::binary);
    // This reads the fixed PCM WAV layout written above, on x86-64 or AArch64 (little-endian).
    file.seekg(kHeaderSize);
    std::vector<std::int16_t> samples(sample_count_);
    file.read(reinterpret_cast<char*>(samples.data()), samples.size() * sizeof(std::int16_t));
    if (!file) throw std::runtime_error("读取 WAV 录音失败 " + path_);
    return samples;
}

}  // namespace audio_demo

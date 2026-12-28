#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace audio_demo {

class WavRecording {
public:
    explicit WavRecording(const std::vector<std::int16_t>& samples);
    ~WavRecording();

    WavRecording(const WavRecording&) = delete;
    WavRecording& operator=(const WavRecording&) = delete;

    const std::string& path() const { return path_; }
    std::vector<std::int16_t> read_samples() const;

private:
    std::string path_;
    std::size_t sample_count_;
};

}  // namespace audio_demo

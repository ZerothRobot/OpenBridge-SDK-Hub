# OpenBridge SDK 音频开发指南

`open_bridge::sdk::Audio` 通过机器人端的 `audio` 节点接收麦克风数据、唤醒事件和听写文本，控制音量，播放文件、URL、文字转语音（TTS）或 PCM。独立客户端在 `standard`、`development` 和 `remote_development` 模式下均可用。

[录放和混音示例](../apps/audio_demo/README.md) · [SDK 开发指南](sdk_guide.md)

## 构建与初始化

使用 C++17，包含 `<open_bridge/audio.hpp>`。通过 `add_subdirectory` 引入 SDK 时，配套的 OpenBridge Comms 支持音频就会默认构建音频组件，也可显式设置 `-DOPEN_BRIDGE_BUILD_AUDIO=ON`。使用已安装的 SDK 时保留下面的 `find_package`，源码集成时只需链接目标。

```cmake
find_package(open_bridge_sdk CONFIG REQUIRED COMPONENTS audio)
target_link_libraries(my_app PRIVATE open_bridge::sdk_audio)
```

- 独立程序用 `Audio audio;` 或 `Audio audio(options);`。网卡依次取 `AudioOptions::interfaces`、`options.config` 指定的本机 TOML 中的 `[dds].interfaces`、默认的 `lo`。远程运行时填写电脑连接机器人的网卡名。`topic_namespace` 应与机器人端一致。
- 在两种开发模式下，已有 `Robot` 的程序用 `Audio audio(robot);` 复用通信连接，同时链接 `open_bridge::sdk` 和 `open_bridge::sdk_audio`。先创建 `Robot`，再创建 `Audio`。使用 SHM 的 `Robot` 不支持挂载音频。不要在运控模型回调里执行播放、写流或等待等阻塞调用。
- 同时使用 `RobotClient` 和独立 `Audio` 时，分两个进程运行。
- 服务发现和请求共用一次 RPC 超时，默认 3 秒。可通过 `AudioOptions::rpc_timeout` 或 `Audio(robot, timeout)` 设置正时长。播放时长不受该值限制。

## 播放和混音

| 调用 | 输入 |
| --- | --- |
| `speak(speed, format, ...)` 或 `speak(speed, mode, format, ...)` | 机器人本地合成。语速 0.5–2.0 倍，格式化后为 1–1024 字节的非空白 UTF-8 文本，不能包含 NUL。 |
| `play_file(path, mode)` | 机器人主机可读的文件路径 |
| `play_url(url, mode)` | 机器人可访问的 HTTP(S) 地址 |
| `play_pcm(samples, count, format, mode)` 或 `play_pcm_bytes(data, size, format, mode)` | 完整 PCM 片段，最长 60 秒，传完再起播 |
| `open_pcm_stream(format, mode)` | 边接收边播放的连续 PCM 流 |

所有音源均可选 `PlaybackMode`。两个轨道可同时播放，每条轨道同时只有一个活动任务。

| 模式 | 轨道 | 背景音乐在主轨播放时 |
| --- | --- | --- |
| `Normal`（默认） | 主轨 | 主轨被音乐占用，新请求返回 `Busy` |
| `Mix` | 叠加轨 | 同时播放，保持音乐音量 |
| `Duck` | 叠加轨 | 叠加声音播出时降低音乐音量，播完自动恢复，音乐进度和系统音量不受影响 |

`Mix` 和 `Duck` 共用同一条叠加轨。新 TTS 可以打断同轨正在进行的 TTS，旧任务进入 `Stopped`。其他占轨冲突返回 `Busy`，不分配新 ID。TTS 模型不可用时返回 `NotReady`。

在音乐已开始播放时，用 `Duck` 播报一句问候。外部文本使用固定的 `"%s"` 格式串传入。

```cpp
#include <open_bridge/audio.hpp>
#include <string>

open_bridge::sdk::PlaybackTask greet(open_bridge::sdk::Audio& audio,
                                     const std::string& text) {
    return audio.speak(1.25f, open_bridge::sdk::PlaybackMode::Duck,
                       "%s", text.c_str());
}
```

### 任务和状态

- `PlaybackTask::ok()` 表示请求获受理。失败时查看 `start_status()`、`start_message()`。受理后用 `id()` 取得 16 字节的 `PlaybackId`，用 `state()` 读取状态、`position_ms`、`status` 和 `message`。
- `on_playback_state()` 会收到其他客户端的播放事件。按 `PlaybackState::id` 区分任务。注册时不补发历史事件，查询本任务可直接用 `task.state()`。
- `task.pause()`、`resume()`、`stop()` 也可写成 `audio.pause(id)`、`audio.resume(id)`、`audio.stop(id)`。控制调用返回 `AudioResult`。暂停请求成功后，等状态变成 `Paused` 再复用该轨道。恢复时沿用原 ID，轨道被占用时返回 `Busy`。暂停满 5 分钟未恢复会失败。连续 PCM 流不支持暂停。
- `done()` 判断是否结束，`wait()` 返回终态，`wait_for(timeout, out)` 在终态可用时返回 `true`。只有 `Completed` 表示播完，`Stopped` 和 `Failed` 也会结束等待。超时返回 `false`，不会自动停止播放。任务句柄析构也不会停止播放，跟踪任务期间请保持 `Audio` 存活。

### PCM 格式与流式回复

输入为无文件头的 S16LE PCM，多声道按采样帧交错排列。`play_pcm()` 和 `write()` 传入所有声道合计的 `int16_t` 样本数，字节接口传字节数。每次写入都要对齐完整采样帧。

| `AudioPcmFormat` | 声道 | 每帧字节 | 20 ms 字节 |
| --- | --- | ---: | ---: |
| `{16000, 1}` | 单声道 | 2 | 640 |
| `{24000, 1}` | 单声道 | 2 | 960 |
| `{48000, 2}`（默认） | 双声道 | 4 | 3840 |

语音服务返回 24 kHz 单声道 PCM 时，一句回复只开一条流。首次收到数据再开流，随后逐块调用 `write()` 或 `write_bytes()`。SDK 自动分块和限速，写入可能阻塞。流未结束、播放缓冲为空且距上次输入已满 5 秒时，机器人会将任务标为 `Failed`。

正常结束调用 `finish()` 发送结束标记，返回的 `PlaybackTask` 沿用流的 ID。提前中止调用 `stop()`。析构不会代发结束标记。下面以一段已打开的裸 PCM 输入流为例。

```cpp
#include <open_bridge/audio.hpp>
#include <array>
#include <istream>
#include <stdexcept>

open_bridge::sdk::PlaybackTask play_reply(open_bridge::sdk::Audio& audio,
                                         std::istream& pcm) {
    auto stream = audio.open_pcm_stream(
        {24000, 1}, open_bridge::sdk::PlaybackMode::Duck);
    if (!stream.ok()) throw std::runtime_error(stream.start_message());
    std::array<std::uint8_t, 960> bytes{};
    while (pcm.read(reinterpret_cast<char*>(bytes.data()), bytes.size()) ||
           pcm.gcount()) {
        auto result = stream.write_bytes(bytes.data(), pcm.gcount());
        if (!result) {
            stream.stop();
            throw std::runtime_error(result.message);
        }
    }
    if (!pcm.eof()) {
        stream.stop();
        throw std::runtime_error("PCM read failed");
    }
    return stream.finish();
}
```

## 麦克风、状态与回调

机器人端的发布开关位于 Redis DB1 的 `3103/6-open_bridge/audio:param:publish`。只需改要启用的项。例如，在机器人上打开听写，其他开关保持原值。

```bash
redis-cli --askpass -n 1 HSET \
  3103/6-open_bridge/audio:param:publish publish_text 1
```

| 开关 | 默认值 | SDK 回调及内容 |
| --- | ---: | --- |
| `publish_pcm` | 1 | `on_mic_pcm()` 接收前端处理后的 16 kHz 单声道 PCM，`on_vad()` 接收语音边界 |
| `publish_raw_pcm` | 1 | `on_mic_raw_info()` 接收格式，`on_mic_raw_pcm()` 接收处理前的 16 kHz 四麦 PCM，按 MIC1 到 MIC4 交错，不含扬声器回采 |
| `publish_text` | 0 | `on_mic_text()` 接收本地听写分句后的 UTF-8 文本 |
| `publish_wake` | 1 | `on_wake()` 接收唤醒词、时间、方位角和置信分 |

两路 PCM 均为 S16LE。`MicPcmFrame::samples` 保存 `int16_t` 样本，`stamp_ns` 为首个采样帧的 Unix 时间戳（纳秒）。收到原始流格式后才会传递四麦数据，`mic_raw_info()` 在此之前返回 `std::nullopt`。

`status()` 返回麦克风、扬声器和音量的最新快照。用 `mic.received`、`speaker.received` 和 `volume_received` 判断各项是否已收到。读取 `volume()` 前先检查 `volume_received`，否则初始值 0 容易被误认为静音。`set_volume(0–100)` 返回 `AudioResult`，成功后机器人异步保存声卡设置。

每种回调再次注册时替换旧回调。传入 `{}` 可取消回调，其中 PCM、原始 PCM、听写和唤醒也会退订对应数据流。`on_status()`、`on_volume()` 和 `on_mic_raw_info()` 注册时如有缓存会先收到快照。两种 PCM 共用一个队列，其余事件共用另一个队列。SDK 单线程串行执行回调，优先处理事件。队列满时丢弃该队列中最早的待处理项，请把耗时工作交给应用线程。

### VAD 语音边界与唤醒

`on_vad()` 接收 `VadState::Start`、`End` 和 `Cancel`。`vad_state()` 在收到首个事件前返回 `std::nullopt`，之后返回最近一次事件。`AudioVadEvent::stamp_ns` 与 PCM 时间轴一致。截取语音时等对应样本收齐，再取 `[Start, End)` 区间。收到 `Cancel` 时放弃该段。

`on_wake()` 只接收订阅后确认的唤醒。默认唤醒词为“你好小桥”，可在机器人端通过 `microphone.keywords_file` 指定自定义词表并重启 Audio。`AudioWakeEvent` 包含检测时间 `stamp_ns`、`keyword`、方位角 `angle_deg`（0–359°）和置信分 `score`（−127 到 0）。角度和分数缺失时各自为 `std::nullopt`。−1 是有效分数，越接近 0 表示匹配越强。不同引擎的分值不宜直接比较。

## 完整示例

以下程序接收听写文本，并在机器人上播放一个文件。两个参数分别是本机 TOML 配置路径和机器人上的音频文件路径。

```cpp
#include <open_bridge/audio.hpp>
#include <chrono>
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: audio_example CONFIG ROBOT_AUDIO_FILE\n";
        return 2;
    }

    open_bridge::sdk::AudioOptions options;
    options.config = argv[1];
    open_bridge::sdk::Audio audio(options);
    audio.on_mic_text([](const std::string& text) {
        std::cout << text << '\n';
    });

    auto task = audio.play_file(argv[2]);
    if (!task.ok()) {
        std::cerr << task.start_message() << '\n';
        return 1;
    }

    open_bridge::sdk::PlaybackState state;
    if (!task.wait_for(std::chrono::seconds(30), state)) {
        task.stop();
        std::cerr << "Playback timed out\n";
        return 1;
    }
    if (state.state != open_bridge::sdk::AudioPlaybackState::Completed) {
        std::cerr << state.message << '\n';
        return 1;
    }
}
```

# Audio Demo

**简体中文** | [English](README.en.md)

启用 `OPEN_BRIDGE_BUILD_AUDIO_DEMO` 后，`apps/audio_demo/` 下可构建两个程序。

- `audio_demo` 用于测试唤醒、听写、录音回放和语音合成。
- `audio_mix_demo` 用于测试[音乐与语音混合播放](#音乐与语音混合播放)，支持在背景音乐上叠加 TTS 或 PCM。

## 机器人配置

在控制台配置中心按需打开 Audio 的发布参数。示例不会替你修改这些开关。听写默认关闭。

| 命令 | 功能 | 所需发布开关 |
| --- | --- | --- |
| `status` | 查询麦克风、扬声器和音量 | 无 |
| `wake` | 仅显示唤醒事件 | `publish_wake` |
| `asr` | 显示听写文字和可用的语音边界 | `publish_text`，显示 VAD 还需 `publish_pcm` |
| `record` | 直接录音 10 秒并回放一次 | `publish_pcm` |
| `speak "你好"` | 由机器人扬声器播放合成语音 | 无 |
| `play URL` | 在机器人播放 HTTP(S) 音频 | 无 |
| `volume 40` | 设置扬声器音量，接受 0 到 100 的整数 | 无 |
| 无子命令 | 唤醒后录放，可重复测试 | `publish_wake`、`publish_pcm`，显示听写还需 `publish_text` |

`wake` 和 `asr` 不录音、不主动播放。机器人自身的唤醒应答仍由 Robot 控制。按 Ctrl+C 退出监听或停止本次播放。

## 构建与运行

在 SDK 根目录构建并启动。远程运行时将 `enp3s0` 换成电脑连接机器人的网卡名。

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON
cmake --build build-x86 --target audio_demo -j
./build-x86/apps/audio_demo/audio_demo status --interface enp3s0
./build-x86/apps/audio_demo/audio_demo asr --interface enp3s0
```

交叉编译到机器人时，使用单独的构建目录并加上 `-DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON`。也可传 `--config FILE` 读取本机 TOML 的 `[dds].interfaces`。未指定网卡时使用 `lo`。用 `--namespace NAME` 指定命名空间。

## 录放测试

不带子命令运行 `audio_demo` 时按以下流程测试。

1. 说已配置的唤醒词（默认“你好小桥”），终端打印 `[唤醒]`、命中的词、方位角和置信分，缺失值显示为 `—`。方位角为 0–359°，置信分为 −127 至 0，越接近 0 表示匹配越强。说话和停顿都会录入同一段 10 秒音频。
2. 终端同步显示 `[VAD] 开始说话`、`[VAD] 说话结束` 及 `[听写]` 文字。录音时长固定为 10 秒。
3. Demo 保存临时 WAV，打印路径和录音峰值，并通过机器人扬声器回放一次。播放结束后自动删除文件。再次唤醒可录下一段，按 Ctrl+C 退出。

WAV 保存在运行 Demo 的主机上。Demo 从文件读取 PCM，通过 SDK 播放，因此在机器人本机和电脑远程运行时都可以执行同样的测试。详见 [SDK 音频接口](../../docs/audio.md)。

## 音乐与语音混合播放

在开发机交叉编译，将 `build-arm/apps/audio_demo/audio_mix_demo` 拷到已安装配套 Comms 的机器人上。此示例无需启用录音。

```bash
cmake -S . -B build-arm -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON
cmake --build build-arm --target audio_mix_demo -j
```

在机器人上运行 `./audio_mix_demo http://127.0.0.1:8000/music.mp3`，将 URL 换成机器人可访问的 10–30 秒 HTTP(S) 音乐。

播放“您好”时，背景音乐临时降低音量，播完恢复，音乐始终使用原播放 ID。还可以在 URL 后依次传入两个短的单声道 S16LE 裸 PCM 文件。第一个按 16 kHz 用 Mix 叠加，第二个按 24 kHz 用 Duck 叠加。示例用文件模拟流式回复，每句只打开一次流。

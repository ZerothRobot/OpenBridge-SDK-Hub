# Audio Demo

[简体中文](README.md) | **English**

Enable `OPEN_BRIDGE_BUILD_AUDIO_DEMO` to build both programs in `apps/audio_demo/`.

- `audio_demo` tests wake word detection, transcription, recording, playback and speech synthesis.
- `audio_mix_demo` [mixes speech with music](#mix-speech-with-music) using synthesized speech or PCM audio.

## Configure the robot

In the robot console, open the configuration center and enable the Audio settings required for your test. The demo leaves these settings unchanged. Transcription is off by default.

| `audio_demo` command | What it does | Required settings |
| --- | --- | --- |
| `status` | Show microphone and speaker status and the current volume | None |
| `wake` | Display wake word events only | `publish_wake` |
| `asr` | Display transcripts and, when available, speech start and end events | `publish_text` for transcripts and `publish_pcm` for voice activity detection (VAD) |
| `record` | Record 10 seconds immediately and play the recording once | `publish_pcm` |
| `speak "你好"` | Play synthesized speech through the robot's speaker | None |
| `play URL` | Play audio from an HTTP or HTTPS URL on the robot | None |
| `volume 40` | Set the speaker volume to an integer from 0 to 100 | None |
| No command | Record and play back audio after each wake word | `publish_wake` and `publish_pcm`, plus `publish_text` for transcripts |

The `wake` and `asr` commands only listen for events. The Robot service controls the robot's own wake word response. Press Ctrl+C to stop listening or end the current playback.

## Build and run

Run these commands from the SDK root. When running on a computer, replace `enp3s0` with its network interface for the connection to the robot.

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON
cmake --build build-x86 --target audio_demo -j
./build-x86/apps/audio_demo/audio_demo status --interface enp3s0
./build-x86/apps/audio_demo/audio_demo asr --interface enp3s0
```

For `audio_demo`, use `--interface NIC` to select an interface or `--config FILE` to read `[dds].interfaces` from a local TOML file. The default interface is `lo`. Use `--namespace NAME` to match the robot's namespace.

To cross-compile for the robot, use a separate build directory and add `-DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON` to the CMake configuration command.

## Record and play back audio

Run `audio_demo` without a command to repeat the test after each wake word.

1. Say the configured wake word (default “你好小桥”). The terminal shows `[唤醒]`, the detected phrase, the direction in degrees (0–359°) and the confidence score (−127 to 0). Scores closer to 0 indicate a stronger match. A dash (`—`) indicates a missing value.
2. Speak into the microphone. The recording lasts 10 seconds, including pauses. The terminal shows `[VAD] 开始说话` when speech starts, `[VAD] 说话结束` when it ends and `[听写]` followed by the transcript when enabled.
3. The demo saves a temporary WAV file on the host running the program and prints its path and peak sample value. It reads PCM data from the file, plays it once through the robot's speaker and deletes the file. Say the wake word again to repeat, or press Ctrl+C to exit.

The same test works on the robot and on a remote computer. See the [SDK audio guide (Chinese)](../../docs/audio.md).

## Mix speech with music

Cross-compile on your development computer and copy `build-arm/apps/audio_demo/audio_mix_demo` to a robot with the matching Comms package installed. This test does not require microphone recording.

```bash
cmake -S . -B build-arm -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON
cmake --build build-arm --target audio_mix_demo -j
```

On the robot, run the following command with an HTTP or HTTPS URL the robot can reach. Choose a 10–30 second track that lasts through the speech and any optional PCM clips.

```bash
./audio_mix_demo http://127.0.0.1:8000/music.mp3
```

The music volume drops while the robot says “您好” and returns to its previous level afterward. The music keeps the same playback ID throughout.

To simulate streamed speech, append two short raw mono S16LE PCM files to the command. The demo opens one stream per clip. It plays the first clip at 16 kHz in `Mix` mode, then the second at 24 kHz in `Duck` mode.

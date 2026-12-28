# OpenBridge SDK

[简体中文](README.md) | **English**

OpenBridge SDK 0.11.0 provides C++17 interfaces for robot control, audio and VR tracking. Choose the robot's operating mode before sending motion commands. For audio or VR, start the corresponding service on the robot.

## Choose an interface

| Task | Operating mode | C++ class | CMake target |
| --- | --- | --- | --- |
| Request standing, walking or built-in actions and send velocity commands | Standard | [RobotClient](include/open_bridge/robot_client.hpp) | `open_bridge::sdk` |
| Read feedback, set joint or motor targets and run ONNX policies | Development or remote development | [Robot](include/open_bridge/sdk.hpp), [Model](include/open_bridge/model.hpp) | `open_bridge::sdk`, `open_bridge::sdk_onnx` |
| Capture four-channel audio, detect wake words, transcribe, synthesize and mix speech | Any, with the Audio service | [Audio](include/open_bridge/audio.hpp) | `open_bridge::sdk_audio` |
| Read 24 body joints, headset and controller poses, and connection status | Any, with the VR gateway | [Vr](include/open_bridge/vr.hpp) | `open_bridge::sdk_vr` |

In standard mode, `open_bridge_robot` handles the remote controller and `/cmd_vel` commands. For low-level control, select development or remote development in the console under **Configuration Center → Operating Mode** (配置中心 → 运行模式).

**Changing modes restarts the robot services.** Stop running tasks, support the robot and confirm that the motors are disabled before switching. See the [architecture diagram (Chinese)](docs/assets/open_bridge-sdk-overview.png).

## Build the SDK

We recommend Ubuntu 22.04 or later, GCC/G++ 11 or later and CMake 3.16 or later. Run the following commands from the SDK root. CMake selects the [bundled dependencies (Chinese)](dependencies/README.md) for the target architecture. Keep the directory structure and symbolic links under `dependencies/` intact.

### Build on an x86_64 computer

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release
cmake --build build-x86 -j"$(nproc)"
```

### Cross-compile for ARM64

Install `gcc-aarch64-linux-gnu`, `g++-aarch64-linux-gnu`, `binutils-aarch64-linux-gnu` and `libc6-dev-arm64-cross`. Use a separate build directory.

```bash
cmake -S . -B build-aarch64 \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-aarch64 -j"$(nproc)"
```

## Build the examples

The three example directories under `apps/` are excluded from the default build. Follow the links for instructions on building and running each example.

| Directory | What you can do |
| --- | --- |
| [robot_client_demo](apps/robot_client_demo/README.en.md) | Use the keyboard to enable motors, request standing, walking or stepping, send velocity commands and monitor the robot. |
| [audio_demo](apps/audio_demo/README.en.md) | Test wake word detection, transcription, recording, playback, speech synthesis and [mixing speech with music](apps/audio_demo/README.en.md#mix-speech-with-music). |
| [deploy](apps/deploy/README.en.md) | Use the bundled URDF and OBJ meshes to detect and avoid self-collisions when returning to standing, then deploy the Walk policy. |

Run these commands from the SDK root to build all examples. One audio option builds both `audio_demo` and `audio_mix_demo`.

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO=ON \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON \
  -DOPEN_BRIDGE_BUILD_DEPLOY=ON
cmake --build build-x86 -j"$(nproc)"
```

## Reference guides in Chinese

- The [SDK guide](docs/sdk_guide.md) covers CMake integration, control loops, feedback and ankle coordinate systems.
- [Device status and troubleshooting](docs/status.md) explains status codes, feedback validity, timeouts and protective actions.
- The [ROS 2 reference](docs/ros2_api.md) lists topics, services and message types. The custom message definitions are in [open_bridge_msgs](ros2/open_bridge_msgs/) and [open_bridge_vr_msgs](ros2/open_bridge_vr_msgs/).
- The [audio guide](docs/audio.md) and [VR guide](docs/vr.md) show how to connect to devices and handle callbacks.

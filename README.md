# OpenBridge SDK

**简体中文** | [English](README.en.md)

OpenBridge SDK 0.11.0 提供四个 C++17 开发入口。控制机器人时先选运行模式。采集音频或读取 VR 数据时，只需启动对应的设备服务。

![OpenBridge SDK 架构图。RobotClient 用于标准模式，Robot 与 Model 用于本机或远程开发，Audio 和 Vr 可在三种模式下使用。](docs/assets/open_bridge-sdk-overview.png)

## 选择开发入口

| 开发任务 | 运行模式 | 头文件与类 | CMake 链接目标 |
| --- | --- | --- | --- |
| [整机控制](docs/sdk_guide.md#3-整机控制) · 站立、行走、内置动作、速度指令 | 标准 | [RobotClient](include/open_bridge/robot_client.hpp) | `open_bridge::sdk` |
| [底层运控](docs/sdk_guide.md#4-底层运控与模型部署) · 读取反馈、更新关节或电机目标、接入 ONNX 策略 | 开发、远程开发 | [Robot](include/open_bridge/sdk.hpp)、[Model](include/open_bridge/model.hpp) | `open_bridge::sdk`、`open_bridge::sdk_onnx` |
| [语音与音频](docs/audio.md) · 四麦采集、唤醒、听写、语音合成与混音 | 全部，需运行 Audio | [Audio](include/open_bridge/audio.hpp) | `open_bridge::sdk_audio` |
| [VR 观测](docs/vr.md) · 人体 24 点、头显、手柄和链路状态 | 全部，需运行 VR 网关 | [Vr](include/open_bridge/vr.hpp) | `open_bridge::sdk_vr` |

标准模式下，`open_bridge_robot` 处理遥控器和 `/cmd_vel` 速度指令。自行接管底层运控时，在控制台「配置中心 → 运行模式」选择开发或远程开发。切换会重启业务服务，操作前先停止任务、承托机器人并确认失能。

## 快速构建

建议使用 Ubuntu 22.04 或更新版本、GCC/G++ 11 或更新版本、CMake 3.16 或更新版本。在 SDK 根目录执行命令。CMake 按目标架构选择 [随包依赖](dependencies/README.md)。保留 `dependencies/` 的目录结构与符号链接。

### 在 x86_64 电脑上编译

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release
cmake --build build-x86 -j"$(nproc)"
```

### 交叉编译到 ARM64

安装 `gcc-aarch64-linux-gnu`、`g++-aarch64-linux-gnu`、`binutils-aarch64-linux-gnu` 和 `libc6-dev-arm64-cross`，使用单独的构建目录。

```bash
cmake -S . -B build-aarch64 \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON -DCMAKE_BUILD_TYPE=Release
cmake --build build-aarch64 -j"$(nproc)"
```

## 构建示例

`apps/` 下有三个示例目录，默认不编译。点击目录名查看构建和运行步骤。

| 示例目录 | 用途 |
| --- | --- |
| [robot_client_demo](apps/robot_client_demo/README.md) | 用键盘请求使能、站立、行走和踏步，发送速度指令并查看机器人状态 |
| [audio_demo](apps/audio_demo/README.md) | 测试唤醒、听写、录音回放、语音合成和[混音播放](apps/audio_demo/README.md#音乐与语音混合播放) |
| [deploy](apps/deploy/README.md) | 使用随附的 URDF 和 OBJ 检查站立复位时的自碰撞、规划避让路径，并部署 Walk 策略 |

在 SDK 根目录执行以下命令即可构建全部示例。音频示例共用一个构建选项，生成 `audio_demo` 和 `audio_mix_demo` 两个程序。

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO=ON \
  -DOPEN_BRIDGE_BUILD_AUDIO_DEMO=ON \
  -DOPEN_BRIDGE_BUILD_DEPLOY=ON
cmake --build build-x86 -j"$(nproc)"
```

## 开发参考

- [SDK 开发指南](docs/sdk_guide.md) 包含 CMake 集成、控制周期、反馈获取和踝关节坐标选择。
- [设备状态与故障处理](docs/status.md) 说明状态枚举、反馈有效性、超时及保护行为。
- [ROS 2 接口](docs/ros2_api.md) 列出话题、服务和消息类型。自定义消息源码位于 [open_bridge_msgs](ros2/open_bridge_msgs/) 和 [open_bridge_vr_msgs](ros2/open_bridge_vr_msgs/)。
- [音频开发指南](docs/audio.md) 和 [VR 观测指南](docs/vr.md) 提供设备接入与回调示例。

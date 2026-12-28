# Robot Client Demo

**简体中文** | [English](README.en.md)

在机器人的标准模式下运行此示例。终端通过 SDK 的 `RobotClient` 请求动作，显示自检和整机状态、策略、VR 状态、速度来源和电量。`Request` 表示请求进度，执行结果以实际状态为准。

## 构建与运行

在 SDK 根目录显式启用示例并编译。

```bash
cmake -S . -B build-x86 -DOPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO=ON
cmake --build build-x86 --target robot_client_demo -j
```

也可通过已安装的 SDK 单独构建。以下命令使用随 SDK 源码提供的 x86 依赖，请按实际位置替换路径。

```bash
sdk_root=/path/to/openbridge_sdk
comms="$sdk_root/dependencies/x86/open_bridge_comms"
cmake -S "$sdk_root/apps/robot_client_demo" -B build \
  -DCMAKE_PREFIX_PATH="$sdk_root/install-sdk;$comms" \
  -DVEXIS_SDK_ROOT="$sdk_root/dependencies/x86/vexis"
cmake --build build -j
```

下例使用 SDK 根目录的构建结果。独立构建时程序路径为 `./build/robot_client_demo`。不传网卡时默认使用 `lo`。可用 `--namespace NAME` 指定命名空间。

```bash
./build-x86/apps/robot_client_demo/robot_client_demo --interface eth0
```

## 按键说明

按键立即生效，无需回车。先承托机器人并清空运动范围。退出程序不会自动失能。

| 按键 | 功能 |
| --- | --- |
| `Z` | 使能电机（`enable_motors()`） |
| `X` | 切换站立（`stand()`；行走中按下会先归零速度再回站立） |
| `C` | 切换到行走策略（`walk()`） |
| `B` | 请求踏步（`stride()`） |
| `V` | 失能电机（`disable_motors()`；先归零速度再失能） |
| `W` / `S` | 前进 / 后退（`±0.20 m/s`） |
| `A` / `D` | 左移 / 右移（`±0.15 m/s`） |
| `Q` / `E` | 左转 / 右转（`±0.50 rad/s`） |
| `Space` | 请求零速度（`stop_velocity()`），遥控器正在控制时不抢占 |
| `Esc` / `Ctrl+C` | 停止速度发送并退出 |

## 推荐操作顺序

1. 启动后确认终端能收到整机状态。持续显示 `waiting` 或 `unknown` 时，先在控制台核对状态。
2. 按 `Z` 使能，待状态变为 `enabled`；按 `X` 站立，待状态变为 `standing`；按 `C` 切到 `walk`。
3. 保持遥控器摇杆回中（若为无遥控器模式需将 Redis `joy:require_connected` 设为 `false`），按住 `W/A/S/D/Q/E` 控制移动，松手约 0.3 秒自动归零停步，或按 `Space` 立即停步。
4. 按 `X` 从行走切回站立；确认机器人已得到支撑后按 `V`，等状态变为 `disabled`，再按 `Esc` 或 `Ctrl+C` 退出。

遥控器随时拥有更高优先级：一旦推动遥控器摇杆，示例会自动停止发送速度并将控制权让给遥控器。

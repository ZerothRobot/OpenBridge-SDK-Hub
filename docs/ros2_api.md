# OpenBridge ROS 2 接口文档

ROS 2 应用可通过 DDS LAN 与机器人通信。下表按功能列出所需的机器人运行模式及对应的 SDK 入口。

> 在机器人控制台的「配置中心 → 运行模式」切换标准模式（`standard`）、本机开发（`development`）或远程开发（`remote`）。远程开发使用 `launch.remote.toml`，对应驱动参数 `--mode remote_development` 和 SDK 枚举 `Mode::RemoteDevelopment`。

## 模式与接口分组总览

| 分组与 SDK 示例 | 运行模式 | 能力范围 |
| :--- | :--- | :--- |
| **[1. 高层产品运控](#1-高层产品运控standard-模式)**<br>`RobotClient` · [键盘遥控](../apps/robot_client_demo/README.md) | **`standard`**（标准模式） | 整机指令、状态/策略查询、`/cmd_vel` 速度控制、控制源状态与控制服务 |
| **[2. 底层运控、传感器与驱动](#2-底层运控传感器与驱动development--remote_development-模式)**<br>`Robot`、`Model` · [Deploy](../apps/deploy/README.md) | **`development`**（本机开发）或 **`remote_development`**（远程开发） | IMU/电机高频数据、关节反馈与目标观测、遥控器、驱动状态与电机驱动服务 |
| **[3. 语音与音频](#3-语音与音频不区分运行模式)**<br>`Audio` · [录放与混音](../apps/audio_demo/README.md) | **不区分运行模式**（需运行 `audio` 节点） | 麦克风 PCM / 四路原始流 / VAD / 唤醒 / 听写、语音合成、播放、混音与音量 |
| **[4. VR 观测](#4-vr-观测)**<br>[`Vr`](vr.md) | **不区分运行模式**（需运行 VR 网关） | 24 点人体追踪、头显和手柄位姿、按键与摇杆、连接状态 |

---

## 连接环境与消息格式查看

将电脑接入机器人 DDS LAN 网卡所在网络。以下以 ROS 2 Humble、Fast DDS、Domain `0`、默认空命名空间为例（配置了 `topic_namespace` 时在名称前加该前缀）：

```bash
source /opt/ros/humble/setup.bash
export RMW_IMPLEMENTATION=rmw_fastrtps_cpp
export ROS_DOMAIN_ID=0
export ROS_LOCALHOST_ONLY=0

ros2 topic list -t
```

### 如何查看完整消息/服务格式

* **标准 ROS 2 类型**（`std_msgs/msg/*`、`sensor_msgs/msg/*`、`geometry_msgs/msg/*`、`std_srvs/srv/*`、`audio_common_msgs/msg/*`）：直接使用 ROS 2 自带包（音频包可用 `sudo apt install ros-humble-audio-common-msgs` 安装），执行 `ros2 interface show <类型名>` 查看字段定义。
* **自定义类型**包括 [`open_bridge_msgs`](../ros2/open_bridge_msgs/) 和 [`open_bridge_vr_msgs`](../ros2/open_bridge_vr_msgs/)。使用 SDK 源码时将下方 `ros2_dir` 指向仓库的 `ros2` 目录，使用已安装的 SDK 时指向 `<prefix>/share/open_bridge/ros2`。`open_bridge_msgs` 依赖 `audio_common_msgs`。仅使用 VR 时可单独执行 `colcon build --packages-up-to open_bridge_vr_msgs`。

```bash
ros2_dir=/path/to/openbridge_sdk/ros2
mkdir -p "$HOME/openbridge_ros2_ws/src"
cp -r "$ros2_dir/open_bridge_msgs" "$ros2_dir/open_bridge_vr_msgs" \
  "$HOME/openbridge_ros2_ws/src/"
cd "$HOME/openbridge_ros2_ws"
colcon build --packages-up-to open_bridge_msgs open_bridge_vr_msgs
source install/setup.bash

ros2 interface show open_bridge_msgs/msg/MotorDriverState
ros2 interface show open_bridge_vr_msgs/msg/BodyFrame
ros2 interface show open_bridge_vr_msgs/msg/VrStatus
```

---

## QoS 策略速查

下表 `depth` 均采用 `Keep Last`，高频话题深度按「发布端 / 订阅端」顺序给出；所有 DDS Service 统一使用 `reliable` + `volatile` + 深度 `16`。

| 代号 | Reliability | Durability | Depth | Lifespan |
| :--- | :--- | :--- | ---: | :--- |
| `kSensorHighFreq` | `best_effort` | `volatile` | 1 / 2 | — |
| `kSensorMidFreq` | `best_effort` | `volatile` | 10 | — |
| `kEventLive` | `reliable` | `volatile` | 16 | — |
| `kCmdDiscrete` | `reliable` | `transient_local` | 1 | 1 s |
| `kStateGlobal` | `reliable` | `transient_local` | 1 | — |
| `kEvent` | `reliable` | `transient_local` | 64 | — |

### 电池状态（所有模式）

订阅 `/open_bridge/battery/state` 可读取电池状态。发布频率为 2 Hz，消息类型为 `sensor_msgs/msg/BatteryState`，QoS 为 `kStateGlobal`。

`voltage` 和 `cell_voltage` 单位为 V，`current` 单位为 A，保留 BMS 原始符号，充放电方向待实机确认，`charge`、`capacity` 和 `design_capacity` 单位为 Ah。`temperature` 和 `cell_temperature` 单位为 °C。`percentage` 范围为 0–1，例如 `0.1` 表示 10%。电池温度取三路有效探头的最高值。未知测量值可为 `NaN`，充放电状态为 `UNKNOWN`。发布端离线或连续 2 秒没有新数据时应停止使用旧值。

---

## 1. 高层产品运控（`standard` 模式）

* **模式要求**：机器人需处于 **`standard`** 模式（在机器人控制台切换）。
* **对应 SDK / 示例**：`RobotClient` / [`apps/robot_client_demo`](../apps/robot_client_demo/README.md)。

### Topics

| Topic | 客户端操作 | 消息类型与 QoS |
| :--- | :--- | :--- |
| `/robot_command` | 发布整机使能、失能、上下电、站立、行走或内置特技请求 | `std_msgs/msg/Int32`<br>`kCmdDiscrete` |
| `/robot_state` | 订阅整机状态变化 | `std_msgs/msg/Int32`<br>`kStateGlobal` |
| `/vr_teleop_state` | 订阅 [VR 遥操](vr.md)阶段 | `std_msgs/msg/Int32`<br>`kStateGlobal` |
| `/vr_teleop_exit_reason` | 订阅 Robot 发布的遥操退出或进入失败原因，供诊断使用 | `std_msgs/msg/Int32`<br>`kStateGlobal` |
| `/strategy_status` | 订阅当前产品策略的变化 | `std_msgs/msg/Int32`<br>`kStateGlobal` |
| `/cmd_vel` | 发布线速度和角速度 | `geometry_msgs/msg/Twist`<br>`kSensorMidFreq` |
| `/velocity_source` | 订阅速度控制权来源的变化 | `std_msgs/msg/Int32`<br>`kStateGlobal` |
| `/open_bridge/joint/feedback` | 订阅解算后的物理关节位置、速度和力矩 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |
| `/open_bridge/joint/target` | 订阅当前下发的物理关节目标 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |

* `/cmd_vel` 用于 `Walk` 和 `Stride`。`linear.x` 表示前进、`linear.y` 表示左移（m/s），`angular.z` 表示左转（rad/s）。建议以 10–20 Hz 发送。超过 `cmd_vel.timeout_sec`（默认 0.5 s）后速度归零，遥控器优先。
* `/vr_teleop_state` 的取值为 `0` 空闲、`1` 准备、`2` 遥操、`3` 回站。
* `/robot_state`、`/strategy_status` 和 `/velocity_source` 仅在状态变化时发布，取值见下表。
* `/open_bridge/joint/feedback` 和 `/open_bridge/joint/target` 仅在有订阅者时发布。反馈按当前关节布局排列。

#### `std_msgs/msg/Int32` 枚举值速查

| `data` | `/robot_command`（请求） | `/robot_state`（整机状态） |
| ---: | :--- | :--- |
| `0` | 失能 | 失能（`Disabled`） |
| `1` | 使能 | 使能中（`Enabling`） |
| `2` | 站立 | 已使能（`Enabled`） |
| `3` | `Walk` | 站立中（`StandingUp`） |
| `4` | 电机下电 | 站立（`Standing`） |
| `5` | 电机上电 | 策略运行（`StrategyRunning`） |
| `6` | 蒙古舞 | 失能中（`Disabling`） |
| `7` | 后空翻 | 故障（`Fault`） |
| `8` | `Breaking` | 已下电（`PoweredOff`） |
| `9` | `Stride` | 上电中（`PoweringOn`） |
| `10` | VR 网关申请进入 | 下电中（`PoweringOff`） |
| `11` | VR 网关取消或退出 | — |
| `99` | — | 开机自检 / 预运行（`PreRun`） |

| `data` | `/strategy_status`（策略） | `/velocity_source`（速度控制源） |
| ---: | :--- | :--- |
| `0` | 无策略（`None`） | 空闲（`Idle`） |
| `1` | `Walk` | 外部速度控制（`CmdVel`） |
| `2` | 蒙古舞（`Mengguwu`） | 遥控器抢占（`Joystick`） |
| `3` | 后空翻（`Backflip`） | 遥控器松手冷却（`JoystickHold`） |
| `4` | `Breaking` | 遥控器松手锁存（`JoystickLatched`） |
| `5` | `Stride` | — |
| `6` | `VrTeleop` | — |

开机自检 / 预运行期间禁止使能和主动运动。电机驱动的 `mode`、IMU 和遥控器驱动的 `state` 也用 `99` 表示预运行，详见[设备状态](status.md)。

### Services

| Service | 作用 | 服务格式 |
| :--- | :--- | :--- |
| `/start_control` | 在已使能或站立状态下打开关节目标执行 | `std_srvs/srv/Trigger` |
| `/stop_control` | 停止策略和关节目标执行，回到已使能状态 | `std_srvs/srv/Trigger` |
| `/reset_joints` | 平滑回到配置的站姿并等待完成 | `std_srvs/srv/Trigger` |

> 以下命令读取当前整机状态。
> ```bash
> ros2 topic echo /robot_state std_msgs/msg/Int32 --once \
>   --qos-reliability reliable --qos-durability transient_local
> ```

---

## 2. 底层运控、传感器与驱动（`development` / `remote_development` 模式）

* **模式要求**：通过 DDS 获取原频 IMU、原始电机反馈或下发电机指令需使用 **`development`**（本机开发）或 **`remote_development`**（远程开发）。`standard` 也可订阅 IMU 预览、电机目标、遥控器与三类驱动状态。
* **对应 SDK / 示例**：`Robot`、`Model` / [`apps/deploy`](../apps/deploy/README.md)（独立示例）。

### Topics

下表路径统一加 `/open_bridge/` 前缀。

| 路径 | 客户端操作 | 消息类型与 QoS |
| :--- | :--- | :--- |
| `imu/data` | 订阅 IMU 姿态四元数、角速度和线加速度 | `sensor_msgs/msg/Imu`<br>`kSensorHighFreq` |
| `motor/feedback` | 订阅解算前的电机位置、速度和力矩 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |
| `motor/target` | 订阅驱动实际下发的电机目标 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |
| `motor/command` | 发布底层电机控制指令 | [`open_bridge_msgs/msg/MotorCommand`](../ros2/open_bridge_msgs/msg/MotorCommand.msg)<br>`kSensorHighFreq` |
| `joint/feedback` | 订阅解算后的物理关节反馈 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |
| `joint/target` | 订阅解算前的物理关节目标 | `sensor_msgs/msg/JointState`<br>`kSensorHighFreq` |
| `joy` | 订阅遥控器原始轴和按键数据（50 Hz） | `sensor_msgs/msg/Joy`<br>`kSensorMidFreq` |
| `imu/status` | 订阅 IMU 驱动的[在线和故障状态](status.md) | [`open_bridge_msgs/msg/ImuDriverState`](../ros2/open_bridge_msgs/msg/ImuDriverState.msg)<br>`kStateGlobal` |
| `motor/status` | 订阅电机驱动的供电、模式、在线掩码、反馈掩码和故障状态 | [`open_bridge_msgs/msg/MotorDriverState`](../ros2/open_bridge_msgs/msg/MotorDriverState.msg)<br>`kStateGlobal` |
| `joy/status` | 订阅遥控器驱动的连接和故障状态 | [`open_bridge_msgs/msg/JoyDriverState`](../ros2/open_bridge_msgs/msg/JoyDriverState.msg)<br>`kStateGlobal` |

* `standard` 模式下，`imu/data` 通过 SHM 保持原频率，DDS 发布频率最高为 60 Hz。`motor/feedback` 通过本机 SHM 传输。
* `motor/target` 在各模式下均可观测，仅在有订阅者且驱动下发新目标时发布。
* `motor/command` 需通过会话、时钟和有效期校验。**建议通过 SDK 的 `Robot::update_target()` 间接下发。**
* `joint/feedback` 和 `joint/target` 由开发程序或 `standard` 模式下的产品程序发布。

### Services（电机驱动提供）

> `standard` 模式下请统一通过第 1 节的高层运控接口操作整机；开发模式下通常由 SDK `Robot` 统一管理电机使能与保活会话。

| 服务名与类型 | 作用 |
| :--- | :--- |
| `/motor_driver/get_motor_layout`<br>[`open_bridge_msgs/srv/GetMotorLayout`](../ros2/open_bridge_msgs/srv/GetMotorLayout.srv) | 查询活动关节名称、装机方向、限位与增益上限 |
| `/enable_motors`<br>`std_srvs/srv/Trigger` | 请求驱动使能电机（使能后需控制端持续发 SDK 保活） |
| `/disable_motors`<br>`std_srvs/srv/Trigger` | 请求驱动失能电机 |
| `/motor_power`<br>`std_srvs/srv/SetBool` | 请求电机整体上电（`data=true`）或下电（`data=false`） |
| `/motor_driver/motor_maintenance`<br>[`open_bridge_msgs/srv/MotorMaintenance`](../ros2/open_bridge_msgs/srv/MotorMaintenance.srv) | 底层 EEPROM / 标零维护事务（供标零工具与控制台使用） |

---

## 3. 语音与音频（不区分运行模式）

* **模式要求**：**不区分机器人运行模式**（`standard` / `development` / `remote_development` 均可使用），只要机器人端 `audio` 节点运行即可。
* **对应 SDK / 示例**：`Audio` / [`apps/audio_demo`](../apps/audio_demo/README.md)（详见 [音频开发指南](audio.md)）。
* **发布开关**：麦克风各话题的发布开关可在机器人控制台或 Redis DB1 `3103/6-open_bridge/audio:param:publish` 调整。

### Topics（以下路径统一加 `/open_bridge/audio/` 前缀）

| 路径 | 客户端操作 | 消息类型与 QoS |
| :--- | :--- | :--- |
| `mic/pcm` | 订阅降噪和回声消除后的麦克风音频 | `audio_common_msgs/msg/AudioDataStamped`<br>`kSensorMidFreq` |
| `mic/raw_pcm` | 订阅四路交错的原始麦克风 PCM | `audio_common_msgs/msg/AudioDataStamped`<br>`kSensorMidFreq` |
| `mic/raw_info` | 订阅原始四路音频的采样率、声道和编码格式 | `audio_common_msgs/msg/AudioInfo`<br>`kStateGlobal` |
| `mic/text` | 订阅 VAD 分句后的在线听写文本（UTF-8） | `std_msgs/msg/String`<br>`kSensorMidFreq` |
| `mic/wake` | 订阅唤醒词、声源角度和原始分数 | [`open_bridge_msgs/msg/AudioWakeEvent`](../ros2/open_bridge_msgs/msg/AudioWakeEvent.msg)<br>`kEventLive` |
| `mic/vad` | 订阅语音开始、结束和取消事件 | [`open_bridge_msgs/msg/AudioVadEvent`](../ros2/open_bridge_msgs/msg/AudioVadEvent.msg)<br>`kEventLive` |
| `mic/status` | 订阅麦克风在线、工作和故障状态 | [`open_bridge_msgs/msg/AudioDeviceStatus`](../ros2/open_bridge_msgs/msg/AudioDeviceStatus.msg)<br>`kStateGlobal` |
| `speaker/pcm` | 发布要播放的 PCM 音频 | [`open_bridge_msgs/msg/SpeakerPcm`](../ros2/open_bridge_msgs/msg/SpeakerPcm.msg)<br>`kEvent` |
| `speaker/state` | 订阅播放任务状态变化，按 `playback_id` 区分任务 | [`open_bridge_msgs/msg/AudioPlaybackState`](../ros2/open_bridge_msgs/msg/AudioPlaybackState.msg)<br>`kEvent` |
| `speaker/status` | 订阅扬声器在线、工作和故障状态 | [`open_bridge_msgs/msg/AudioDeviceStatus`](../ros2/open_bridge_msgs/msg/AudioDeviceStatus.msg)<br>`kStateGlobal` |
| `speaker/volume` | 订阅扬声器当前音量（0–100%） | `std_msgs/msg/UInt8`<br>`kStateGlobal` |

* `mic/pcm` 使用 16 kHz 单声道 S16LE 格式，与 `mic/vad` 共用时间轴。
* `speaker/pcm` 支持 16 或 24 kHz 单声道、48 kHz 双声道，编码为 S16LE，每块最多 16384 字节。

### Services（以下路径统一加 `/open_bridge/audio/` 前缀）

| 服务路径与类型 | 作用 |
| :--- | :--- |
| `speaker/play`<br>[`open_bridge_msgs/srv/PlayAudio`](../ros2/open_bridge_msgs/srv/PlayAudio.srv) | 发起播放任务（本地文件 / URL / PCM 片段 / PCM 流）并取得 `playback_id` |
| `speaker/speak`<br>[`open_bridge_msgs/srv/Speak`](../ros2/open_bridge_msgs/srv/Speak.srv) | 按 0.5–2.0 倍语速播报 UTF-8 文本并取得 `playback_id`，文本最长 1024 字节 |
| `speaker/control`<br>[`open_bridge_msgs/srv/ControlPlayback`](../ros2/open_bridge_msgs/srv/ControlPlayback.srv) | 按 `playback_id` 暂停、恢复或停止播放任务 |
| `speaker/set_volume`<br>[`open_bridge_msgs/srv/SetSpeakerVolume`](../ros2/open_bridge_msgs/srv/SetSpeakerVolume.srv) | 设置扬声器音量（0–100） |

`speaker/play` 和 `speaker/speak` 的 `playback_mode` 取值为 `0` 主轨、`1` 叠加、`2` 叠加期间降低主轨音量。两个叠加模式共用一条轨道。每个任务用独立的 `playback_id` 控制。同一轨道上的新 TTS 打断旧 TTS，其他占用冲突返回 `Busy`。

---

## 4. VR 观测

各模式均可订阅 VR 网关发布的数据。下表路径统一加 `/open_bridge/vr/` 前缀。整机遥操阶段由标准模式的 Robot 通过 `/vr_teleop_state` 单独发布。

| 路径 | 内容 | 消息类型与 QoS |
| :--- | :--- | :--- |
| `body` | 24 点人体位姿、跟踪状态、位置和朝向有效掩码 | [`open_bridge_vr_msgs/msg/BodyFrame`](../ros2/open_bridge_vr_msgs/msg/BodyFrame.msg)<br>`kSensorHighFreq` |
| `status` | 连接与跟踪状态、手柄有效掩码、网络往返时间 | [`open_bridge_vr_msgs/msg/VrStatus`](../ros2/open_bridge_vr_msgs/msg/VrStatus.msg)<br>`kStateGlobal` |
| `head/pose`、`left/pose`、`right/pose` | 头显、左右手柄位姿 | `geometry_msgs/msg/PoseStamped`<br>`kSensorHighFreq` |
| `left/joy`、`right/joy` | 左右手柄摇杆、扳机、握把与按键 | `sensor_msgs/msg/Joy`<br>`kSensorMidFreq` |

使用数据前检查跟踪状态和对应的有效位。坐标系、时间戳和 SDK 读取示例见 [VR 观测](vr.md)。

---

> 已在 ROS 2 Humble（`rmw_fastrtps_cpp`）与本机模拟节点之间验证标准消息与 `Trigger` 服务互通；自定义 `open_bridge_msgs` 类型的互通请在目标 ROS 2 环境编译上述消息包后验证。

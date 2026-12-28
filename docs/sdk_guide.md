# OpenBridge SDK 开发指南

OpenBridge SDK 0.11.0 通过四个 C++17 入口分别提供整机控制、底层运控、语音与音频、VR 观测。构造相应对象时才建立通信。

[构建 SDK](../README.md) · [ROS 2 接口](ros2_api.md) · [状态与故障](status.md) · [音频](audio.md) · [VR 观测](vr.md)

- [1. 四个开发入口与运行模式](#1-四个开发入口与运行模式)
- [2. 头文件与 CMake 集成](#2-头文件与-cmake-集成)
- [3. 整机控制](#3-整机控制)
- [4. 底层运控与模型部署](#4-底层运控与模型部署)
  - [快速上手示例](#42-快速上手示例)
  - [Robot 与 Model API 速查](#43-robot-与-model-api-速查)
  - [关节顺序与训练映射](#44-关节顺序与训练映射)
  - [安全边界与必读须知](#45-安全边界与必读须知)
- [5. 语音与音频](#5-语音与音频)
- [6. VR 观测](#6-vr-观测)

## 1. 四个开发入口与运行模式

![OpenBridge SDK 的四个开发入口和适用模式](assets/open_bridge-sdk-overview.png)

| SDK 入口与示例 | 任务 | 控制台模式 |
| --- | --- | --- |
| `RobotClient`<br>[键盘遥控](../apps/robot_client_demo/README.md) | 使用内置动作、切换策略、发送 `/cmd_vel` | 标准（`standard`） |
| `Robot`、`Model`<br>[纯关节控制与模型推理](#42-快速上手示例) | 获取传感器快照、下发关节或电机目标、运行 ONNX 模型 | 开发（`development`）或远程开发（`remote`） |
| `Audio`<br>[录放与混音](../apps/audio_demo/README.md) | 采集四麦音频、接收唤醒与听写、播放语音和音乐 | 全部，需运行 Audio |
| `Vr`<br>[读取手腕位置](vr.md#读取人体数据) | 读取 24 点人体、头显、手柄与网络质量 | 全部，需运行 VR 网关 |

在「配置中心 → 运行模式」切换模式会重启业务服务。先停止任务并支撑机器人，确认电机已失能或断电。远程开发的启动配置名为 `remote`，SDK 选择 `Mode::RemoteDevelopment`，Deploy 命令行参数为 `--mode remote_development`。

### 电池状态

`RobotClient` 和 `Robot` 均提供 `std::optional<BatteryState> battery_state() const`。构造对象后自动订阅，查询直接读取本地快照。尚未收到数据、收到无效数据、发布端离线或连续 2 秒没有新样本时返回 `std::nullopt`。超时按接收端的单调时钟计算，远程电脑无需和机器人同步墙钟。

`BatteryState` 的字段和单位与 [ROS 2 电池状态](ros2_api.md#电池状态所有模式) 一致，消息头展开为 `stamp_ns`（源端 Unix 纳秒）和 `frame_id`。先检查 `present`，再读取需要的测量值。未知测量值可为 `NaN`。下例用 `<cmath>` 和 `<iostream>` 输出电量百分比。

```cpp
// client 可以是 RobotClient 或 Robot
const auto battery = client.battery_state();
if (battery && battery->present && std::isfinite(battery->percentage)) {
    std::cout << battery->percentage * 100.0f << "%\n";
}
```

以下三个 `uint8_t` 字段沿用 ROS 2 `sensor_msgs/msg/BatteryState` 的取值，`0` 均表示未知。

| 字段 | 取值 |
| --- | --- |
| `power_supply_status` | 1 充电中，2 放电中，3 未充电，4 已充满 |
| `power_supply_health` | 1 正常，2 过热，3 失效，4 过压，5 其他故障，6 过冷，7 看门狗超时，8 安全计时器超时 |
| `power_supply_technology` | 1 镍氢，2 锂离子，3 锂聚合物，4 磷酸铁锂，5 镍镉，6 锂锰 |

---

## 2. 头文件与 CMake 集成

### 公共头文件一览

| 头文件与所属目标 | 作用 |
| :--- | :--- |
| [open_bridge/robot_client.hpp](../include/open_bridge/robot_client.hpp)<br>`open_bridge::sdk` | `RobotClient` 高层入口：产品指令、`/cmd_vel` 速度控制与状态查询 |
| [open_bridge/sdk.hpp](../include/open_bridge/sdk.hpp)<br>`open_bridge::sdk` | `Robot` 核心入口：`Options`、`Feedback`、`DeviceStatus`、`Diagnostics`、`JointTarget`、`MotorTarget`、`MotionTask` |
| [open_bridge/robot_model.hpp](../include/open_bridge/robot_model.hpp)<br>`open_bridge::sdk` | `RobotModel`、`MotorLayout`、`JointVector` |
| [open_bridge/kinematics.hpp](../include/open_bridge/kinematics.hpp)<br>`open_bridge::sdk` | `ParallelAnkle` 并联脚踝正解、逆解和雅可比 |
| [open_bridge/logging.hpp](../include/open_bridge/logging.hpp)<br>`open_bridge::sdk` | 可选日志接收钩子 `logging::set_sink()` |
| [open_bridge/model.hpp](../include/open_bridge/model.hpp)<br>`open_bridge::sdk_onnx` | `Model` ONNX 推理基类、`resolve_model_joints()`、`projected_gravity()`、`ObservationHistory<Steps>` |
| [open_bridge/audio.hpp](../include/open_bridge/audio.hpp)<br>`open_bridge::sdk_audio` | `Audio`、`PlaybackMode`、`PlaybackTask`、`PcmStream` |
| [open_bridge/vr.hpp](../include/open_bridge/vr.hpp)<br>`open_bridge::sdk_vr` | `Vr`、`VrBodyFrame`、`VrPose`、`VrJoy`、`VrStatus` |

### 方式 A：源码子目录集成（推荐）

将 SDK 仓库检出到应用的 `sdk/`，在应用根 `CMakeLists.txt` 按需链接目标：

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_app LANGUAGES CXX)

set(OPEN_BRIDGE_SDK_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/sdk")
set(OPEN_BRIDGE_INSTALL_SDK OFF CACHE BOOL "Install SDK development files")
include("${OPEN_BRIDGE_SDK_ROOT}/cmake/BundledDependencies.cmake")
add_subdirectory("${OPEN_BRIDGE_SDK_ROOT}" open_bridge_sdk)

add_executable(my_app main.cpp)
# 高层控制或纯关节控制：open_bridge::sdk
# 接入 ONNX 策略模型：  open_bridge::sdk_onnx（自动传递 open_bridge::sdk）
# 语音与音频可链接 open_bridge::sdk_audio，VR 观测可链接 open_bridge::sdk_vr
target_link_libraries(my_app PRIVATE open_bridge::sdk)
open_bridge_runtime(my_app)
```

### 方式 B：安装 SDK 后使用 `find_package`

在 SDK 根目录安装到本地前缀。以下示例在 x86_64 电脑上使用随包的 Comms 与 Vexis。保留原始 `dependencies/` 目录，或指定匹配架构的外部依赖。

```bash
sdk_root="$PWD"
cmake -S . -B build-sdk -DCMAKE_BUILD_TYPE=Release
cmake --build build-sdk -j"$(nproc)"
cmake --install build-sdk --prefix "$sdk_root/install-sdk"
```

在应用的 `CMakeLists.txt` 中引用 SDK。只使用整机控制时可省略 `COMPONENTS audio` 和 `open_bridge::sdk_audio`。

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_app LANGUAGES CXX)
find_package(open_bridge_sdk 0.11.0 CONFIG REQUIRED COMPONENTS audio)
add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE
    open_bridge::sdk
    open_bridge::sdk_audio)
```

在同一终端指定应用源码目录后构建。

```bash
app=/path/to/my_app
comms="$sdk_root/dependencies/x86/open_bridge_comms"
cmake -S "$app" -B "$app/build" \
  -DCMAKE_PREFIX_PATH="$sdk_root/install-sdk;$comms" \
  -DVEXIS_SDK_ROOT="$sdk_root/dependencies/x86/vexis"
cmake --build "$app/build" -j"$(nproc)"
```

---

## 3. 整机控制

* **机器人模式要求**：**`standard`（标准模式）**，由机器人端的 `open_bridge_robot` 统一管理状态机、内置策略与电机安全。
* **参考示例工程**：[`apps/robot_client_demo`](../apps/robot_client_demo/README.md)（支持 `Z` 使能、`X` 站立、`C` 行走、`B` 踏步、`V` 失能、`W/A/S/D/Q/E` 发送速度、`Space` 发送零速度）。
* **网络配置**：电脑通过局域网连接时，在 `RobotClientOptions::interfaces` 填写电脑连向机器人的网卡名（默认 `{"lo"}`），`topic_namespace` 与产品程序保持一致。在机器人本机运行交叉编译客户端时，机器人需已安装配套 Comms 运行库。

### 3.1 `RobotClient` 接口速查（`open_bridge/robot_client.hpp`）

| 分类 | 接口与说明 |
| :--- | :--- |
| **构造配置** | `RobotClient(const RobotClientOptions&)`<br>`interfaces`（默认 `{"lo"}`）、`topic_namespace`（默认空）、`rpc_timeout`（默认 `5000 ms`） |
| **上下电与使能** | `power_on()` / `power_off()`<br>`enable_motors()` / `disable_motors()`<br>请求电机上/下电或使能/失能，返回 `true` 表示请求已提交 |
| **内置动作与策略** | `stand()` / `walk()` / `stride()`<br>`mengguwu()` / `backflip()` / `breaking()`<br>请求站立、行走、踏步或内置动作；执行结果通过状态查询确认 |
| **速度控制<br>`/cmd_vel`** | `set_velocity(double vx, double vy, double vyaw)`<br>`stop_velocity()`<br>向 `Walk` / `Stride` 发送一帧速度（`vx` 前进 m/s、`vy` 左移 m/s、`vyaw` 左转 rad/s）；`stop_velocity()` 发送全零速度 |
| **[VR 遥操阶段](vr.md)** | `vr_teleop_state()`<br>返回 `std::optional<VrTeleopState>`，未收到或发布端离线时返回空 |
| **状态查询** | `robot_state()` → `std::optional<RobotState>`<br>`strategy_status()` → `std::optional<RobotStrategy>`<br>`velocity_source()` → `std::optional<VelocitySource>`<br>未收到或发布端离线时返回空 |
| **电池状态** | `battery_state()`<br>返回 [电池状态](#电池状态) 快照 `std::optional<BatteryState>` |
| **底层控制服务（RPC）** | `start_control()` / `stop_control()` / `reset_joints()`<br>阻塞等待服务端返回 `ActionResult`（超时由 `rpc_timeout` 控制） |

### 3.2 速度控制与遥控器仲裁要点

1. **周期发送与超时归零**：进入 `Walk` 或 `Stride` 后，应用应以约 **10–20 Hz** 周期调用 `set_velocity()`；SDK 不在后台自动续发。停发超过 `cmd_vel.timeout_sec`（默认 `0.5 s`）后，机器人自动归零停步。
2. **遥控器始终优先**：推动遥控器摇杆会立刻抢占控制权，速度限幅与遥控器共用 `joy` 配置组上限。松手后的交还方式可在机器人控制台修改 `3103/4-open_bridge/robot` 的 `cmd_vel` 配置：
   * `joy_override_policy = "hold"`（默认）：松手保持零速冷却 `joy_hold_sec`（默认 `1.0 s`）后，接受冷却结束后新到达的 `cmd_vel`。
   * `joy_override_policy = "latch"`：松手后保持锁存，直到上层发一次零速或停发超时后才交还。
3. **无遥控器运行**：当机器人 Redis 中 `joy:require_connected = false` 时，未连接遥控器或遥控器掉线不影响 `set_velocity()`；为 `true` 时需保持遥控器在线。
4. **控制权感知**：通过 `velocity_source()` 可观察当前状态（`Idle` / `CmdVel` / `Joystick` / `JoystickHold` / `JoystickLatched`），发现遥控器介入时上层可及时暂停下发。

### 3.3 读取整机状态

下例只查询状态。DDS 发现需要时间，连接初期可能返回空值。收到 `RobotState::PreRun`（99）时，等待自检结束并确认返回的状态。自检通过后仍需手动使能。

```cpp
#include <open_bridge/robot_client.hpp>
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    using namespace open_bridge::sdk;
    RobotClientOptions options;
    options.interfaces = {"eth0"};  // 改为连接机器人的网卡名
    RobotClient client(options);
    for (int i = 0; i < 30; ++i) {
        if (auto state = client.robot_state()) {
            std::cout << "robot_state=" << static_cast<int>(*state) << '\n';
            return 0;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::cerr << "No robot state received\n";
    return 1;
}
```

请求内置动作时分步检查结果。先确认 `enable_motors()` 返回成功并等到 `RobotState::Enabled`，再请求 `stand()`。待状态为 `Standing` 后请求 `walk()`，等 `strategy_status()` 返回 `RobotStrategy::Walk` 再周期发送速度。任一步骤请求失败、超时或进入故障状态，都应停止后续操作。交互示例见 [Robot Client Demo](../apps/robot_client_demo/README.md)。

## 4. 底层运控与模型部署

在机器人本机运行时选择 `Mode::Development`。电脑远程开发时选择 `Mode::RemoteDevelopment`，在应用 TOML 的 `[dds].interfaces` 中填写连接机器人的网卡名。可用 `Options::interfaces` 覆盖该列表。

使用独立 Walk 示例时，可参考源码仓库 `apps/deploy` 目录中的 `src/models/walk.cpp` 和 `src/run_walk.cpp`。

### 4.1 架构与分层

```mermaid
flowchart TB
    L4["用户应用（策略 / 遥控 / 业务状态机）"]
    ONNX["可选模块：open_bridge::sdk_onnx<br/>Model 推理循环 · 张量绑定 · 观测辅助"]
    L3["Layer 03 运动控制：open_bridge::sdk<br/>500 Hz 物理关节控制 · 踝关节并联解算 · 平滑回位"]
    L2["Layer 02 数据层：open_bridge::sdk<br/>线程安全 Feedback / DeviceStatus / Diagnostics 快照 · 事件回调"]
    L1["Layer 01 安全保护：open_bridge::sdk<br/>实际关节越界 · 电机错误 · 反馈超时 · 自动保护性失能"]

    L4 --> ONNX --> L3
    L4 --> L3
    L3 --> L2 --> L1
```

* 只需读写传感器与下发关节目标：链接 `open_bridge::sdk`（零 ONNX Runtime 依赖）。
* 需要运行 ONNX 策略模型：链接 `open_bridge::sdk_onnx`（自动传递 `open_bridge::sdk`）。

### 4.2 快速上手示例

#### 示例 A：纯关节控制（不依赖 ONNX）

**运行此示例会使能、回到站姿并最终失能。** 先承托机器人、清空运动范围，核对应用配置文件中的关节顺序、站姿和增益。将示例路径换成自己的配置文件。

```cpp
#include "open_bridge/sdk.hpp"
#include <chrono>
#include <iostream>
#include <thread>

int main() {
    try {
        open_bridge::sdk::Options options;
        options.config = "config/deploy.toml";
        // 电脑远程开发用 RemoteDevelopment；部署到机器人本机用 Development
        options.mode = open_bridge::sdk::Mode::RemoteDevelopment;

        open_bridge::sdk::Robot robot(options);
        // 使能电机，等待控制目标
        robot.enable_motors();
        // 平滑回到 TOML 配置的 [stand.position] 并保持
        robot.reset_joints();
        // 打开目标执行门（true = 要求 IMU 数据有效）
        robot.start_control(true);

        const auto base = robot.stand_position();
        for (int i = 0; i < 250; ++i) {
            robot.rethrow_if_failed();
            const auto fb = robot.feedback();
            if (!fb.joints.sample.fresh) break;

            open_bridge::sdk::JointTarget target;
            target.position = base;   // kp/kd 留空时使用应用 [gains] 默认增益
            robot.update_target(target);
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        }

        robot.stop_control(open_bridge::sdk::StopMode::Idle);
        robot.disable_motors();
    } catch (const std::exception& e) {
        std::cerr << "error: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
```

#### 示例 B：继承 `sdk::Model` 接入 ONNX 策略

继承 `open_bridge::sdk::Model`，在构造函数中用 `bind_input()` / `bind_output()` 绑定固定大小的成员缓冲区，并实现 `set_input()` 与 `set_output()`。每轮推理自动执行：**读取最新 `Feedback` → `set_input()` → ONNX 推理 → `set_output()`**。

```cpp
#include "open_bridge/model.hpp"
#include <array>
#include <stdexcept>
#include <vector>

class MyPolicy : public open_bridge::sdk::Model {
public:
    MyPolicy(open_bridge::sdk::Robot& robot, const std::string& onnx_path,
             const std::vector<std::string>& training_joints)
        : Model(robot, onnx_path),
          model_to_joint_(open_bridge::sdk::resolve_model_joints(
              robot.model(), training_joints)),
          stand_position_(robot.stand_position()),
          obs_(720, 0.0f),
          actions_(21, 0.0f),
          history_(72) {
        if (model_to_joint_.size() != actions_.size()) {
            throw std::invalid_argument(
                "model joint list must match output dimension");
        }
        // 张量名称、类型和形状须与导出 ONNX 一致。
        // 运行期间不得对绑定 vector 扩容。
        bind_input("obs", obs_, {1, 720});
        bind_output("actions", actions_, {1, 21});
    }

private:
    void set_input(const open_bridge::sdk::Feedback& fb) override {
        if (!fb.imu.sample.fresh || !fb.joints.sample.fresh) {
            throw std::runtime_error("sensor feedback stale");
        }
        if (first_step()) {
            history_.reset();
            last_action_.fill(0.0f);
        }
        const auto gravity =
            open_bridge::sdk::projected_gravity(fb.imu.orientation);

        std::array<float, 72> frame{};
        for (int i = 0; i < 3; ++i) {
            frame[i] = static_cast<float>(fb.imu.angular_velocity[i]);
            frame[3 + i] = static_cast<float>(gravity[i]);
        }
        // 按训练关节顺序填装位置、速度与上次输出。
        // 此处省略速度指令与归一化细节。
        for (std::size_t i = 0; i < model_to_joint_.size(); ++i) {
            const auto phys = model_to_joint_[i];
            frame[9 + i] = static_cast<float>(fb.joints.position[phys]);
            frame[30 + i] = static_cast<float>(fb.joints.velocity[phys]);
            frame[51 + i] = last_action_[i];
        }
        history_.push(frame);
        obs_ = history_.values();
    }

    void set_output() override {
        auto target = stand_position_;
        for (std::size_t i = 0; i < model_to_joint_.size(); ++i) {
            last_action_[i] = actions_[i];
            target[model_to_joint_[i]] = actions_[i];
        }
        update_target(target);
    }

    std::vector<std::size_t> model_to_joint_;
    open_bridge::sdk::JointVector stand_position_;
    std::vector<float> obs_;
    std::vector<float> actions_;
    open_bridge::sdk::ObservationHistory<10> history_;
    std::array<float, 21> last_action_{};
};
```

以下代码放在持有 `robot` 和 `training_joints` 的应用中。请替换 ONNX 路径，按实际模型的张量定义、关节顺序、缩放和偏置调整示例。示例假定输出为关节位置，单位为弧度。

```cpp
auto policy = robot.make_model<MyPolicy>(
    open_bridge::sdk::resolve_model_path("walk/98_01.onnx"),
    training_joints);
robot.enable_motors();
robot.reset_joints();
robot.start_control(true);
policy->start(50.0);    // 50 Hz 推理循环
robot.wait();           // 阻塞等待 SIGINT/SIGTERM，同时检查后台异常
policy->stop();         // 停止推理并撤销该模型输出，继续保活
robot.stop_control();
robot.disable_motors();
```

### 4.3 `Robot` 与 `Model` API 速查

#### 构造配置 `open_bridge::sdk::Options`

| 字段 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `config` | 必填 | 应用 TOML 路径，可配置 `[dds]`、`[control]`、`[stand.position]` 和 `[gains]` |
| `mode` | `Mode::Development` | `Mode::Development`（机器人本机或已对时主机）或 `Mode::RemoteDevelopment`（电脑远程开发） |
| `interfaces` | 空（读取 TOML `[dds].interfaces`） | 可选覆盖当前主机使用的网卡名称列表 |
| `topic_namespace` | 空 | 可选话题命名空间前缀（通常留空，与驱动一致） |
| `enable_process_lock` | `false` | 设为 `true` 时启用单机进程锁，防止同一主机重复启动多个控制程序 |

#### 硬件与控制生命周期

| 方法 | 说明 |
| :--- | :--- |
| `set_motor_power(bool on)` | 控制电机整体上电/断电；**上电后仍保持失能** |
| `enable_motors()` | 请求驱动使能电机并等待全部电机进入 MIT 模式，初始增益和前馈力矩为零，不启动模型 |
| `disable_motors()` | 停止控制并请求驱动 RESET 失能 |
| `reset_joints()`<br>`reset_joints_async()` | 平滑回到 TOML `[stand.position]` 并保持（**会真实运动**，不是标零）。异步版本返回可取消的 `MotionTask`（`done()`、`wait()`、`cancel()`） |
| `move_to(pos)`<br>`move_to_async(pos)` | 平滑移动到指定物理关节目标并保持；回位期间不接收外部 `update_target()` |
| `start_control(bool require_imu = false)` | 打开目标执行门；`require_imu=true` 时要求 IMU 反馈有效且未过期 |
| `begin_handover(std::chrono::milliseconds duration)` | 关闭旧目标入口。新目标到达后，在指定时长内从最后一次成功发送的目标平滑过渡到实时目标 |
| `update_target(JointVector / JointTarget)` | 按驱动槽位更新全部关节目标，不触发额外发送。留空的 `kp`、`kd` 使用应用 `[gains]` 默认增益 |
| `update_motor_target(MotorTarget)` | 按 `feedback().motor` 的原始槽位和编码器方向更新全部电机目标。必须填满 `position`、`kp`、`kd`，`velocity` 和 `effort` 留空时按零处理 |
| `stop_control(StopMode mode = StopMode::Idle)` | 关闭目标执行门。`Idle` 撤销目标并进入空闲，`Hold` 保持当前位置。两者都保留使能会话 |
| `trip_safety(reason)` | 由应用主动触发底层安全保护（撤销目标并请求失能，锁存 `status().motion.fault`） |
| `read_motor_parameter`<br>`write_motor_parameter` | 通过驱动维护服务按需读写电机参数 |

为兼容旧代码，`RobotState::Damping` 和 `StopMode::Damping` 分别保留为 `RobotState::Enabled` 和 `StopMode::Idle` 的别名。

切换同一坐标空间的两个模型时，可在应用线程调用以下接口。旧模型必须已经发出有效目标。

```cpp
robot.begin_handover(std::chrono::milliseconds{200});
old_model->stop();
robot.start_control(true);
new_model->start(50.0);
```

从已完成的站立保持切入模型时，省略停止旧模型这一步。过渡时长必须为正，从控制循环取到首个有效新目标开始计算。位置、速度、前馈力矩、KP 和 KD 使用同一五次曲线过渡。等待首帧最多使用旧目标的剩余有效时间，静态保持时最多等待一个指令超时周期。超时后撤销目标并回到空闲。调用 `stop_control()` 或失能可立即中止过渡。

#### 数据快照、诊断与事件回调

固定频率的控制循环用 `feedback()` 读取最新快照，`deploy` 的 50 Hz 模型可直接用 `set_input()` 收到的快照。需要跟随电机反馈计算时，用 `wait_feedback()` 等待新帧。两种方式都用 `update_target()` 提交目标。

```cpp
bool wait_feedback(Feedback& feedback,
                   std::chrono::milliseconds timeout) const;
```

每个线程首次调用时等待新帧。之后若已有未读的有效电机反馈，立即返回关节解算成功的最新一帧，否则等待。成功时将快照写入 `feedback` 并返回 `true`，IMU 和遥控器取缓存。超时返回 `false`，保留 `feedback` 和读取进度。只阻塞调用线程，不改变后台控制频率。

在有隔离核的主板上，Standard 和 Development 模式通过 Vexis 将进程内接收线程和共享串行回调线程绑定到首个隔离核，分别请求 `SCHED_FIFO` 60 和 50。DDS 的 Data Sharing 监听使用接收优先级，SHM 反馈由共享串行回调线程读取。第二个隔离核上的控制线程请求 60。实时调度需要系统授权。共享回调中应避免推理、阻塞 I/O 或等待下一帧。`wait_feedback()` 不改变调用线程的 CPU 亲和性和优先级。

| 方法 | 说明 |
| :--- | :--- |
| `feedback()` | 线程安全返回最新传感器快照：`motor`、`joints`、`imu`（四元数 `w,x,y,z`、角速度、线加速度）、`joy`。使用前须检查 `sample.fresh` 与 `joy.connected` |
| `status()` | 返回 `motor`、`imu`、`joy` 设备状态与当前进程 `motion` 保护状态，详见 [status.md](status.md) |
| `battery_state()` | 返回独立的 [电池状态](#电池状态) 快照 `std::optional<BatteryState>` |
| `diagnostics()` | 返回运行诊断快照：控制模式、`control_ticks`、`published_commands`、`feedback_sequence`、`imu_sequence`、`online_mask`、`feedback_mask`、逐电机采样单调时间与错误码 |
| `on_joy(callback)`<br>`on_status(callback)` | 注册遥控器或状态变化回调；**在 SDK 内部锁外派发**，回调中不要做长时间阻塞操作 |
| `model()`<br>`joint_names()` | 获取本次初始化绑定的机器人拓扑和关节顺序 |
| `query_motor_layout()` | 向驱动查询最新布局，返回 `MotorLayout`（含驱动 `boot_id` 和关节模型） |
| `stand_position()`<br>`default_kp()`<br>`default_kd()` | 获取应用配置的站姿和 `[gains]` 默认增益 |
| `wait(seconds = 0)`<br>`rethrow_if_failed()` | 阻塞等待信号并监测后台异常；`rethrow_if_failed()` 立即重抛后台异常（不消费） |
| `logging::set_sink(sink)` | 位于 `open_bridge/logging.hpp`，接管 SDK 诊断日志输出并返回之前的 `Sink` |

#### `Model` 进阶能力（`open_bridge/model.hpp`）

* `policy->start(50.0)` 保持最新目标，等同于 `TargetInterpolation::None`。每次启动单独选择。
* `policy->start(50.0, open_bridge::sdk::TargetInterpolation::Hermite)` 在控制循环中对相邻位置目标做单调三次插值。首帧作为起点，后续每段用一个推理周期（50 Hz 时为 20 ms），受各轴速度上限约束，大步长可能无法在一周期内到达。新帧从当前插值位置接续，缺帧时到段末保持，原指令超时仍生效。速度前馈、力矩和增益按原目标下发。启用前请验证策略对跟踪延迟的容忍度。
* `bind_input` / `bind_output` 支持 `float`、`double`、`int32_t`、`int64_t` 四种张量类型，支持多输入多输出。
* `first_step()`：每次 `start()` 后首次进入 `set_input()` 时返回 `true`，适合重置历史滑窗。
* `input_tensors()` / `output_tensors()` / `model_metadata()`：读取已加载 ONNX 模型的张量描述与自定义 metadata。
* `run_once()`：同步执行单次推理（用于构造期预热或离线参考生成，不可在 `start()` 运行期间调用）。
* `statistics()`：获取已完成推理次数、最近一次起止时间与耗时（单调时钟纳秒）。
* `resolve_model_path(configured_path, fallback_dir)`：优先按绝对路径、可执行文件相邻 `models/`、回退目录解析模型文件。

### 4.4 关节顺序与训练映射

#### 选择模型的踝坐标

按训练时的踝坐标为每个模型选择一次。原有构造方式默认使用 `AnkleSpace::Joint`，无需修改 ONNX 或增加配置文件。

```cpp
// 关节空间模型
MyModel(sdk::Robot& robot, const std::string& path)
    : Model(robot, path, 50.0) {}

// 电机空间模型
MyMotorModel(sdk::Robot& robot, const std::string& path)
    : Model(robot, path, 50.0, sdk::AnkleSpace::Motor) {}
```

模型的 `set_input()` 读取 `feedback.joints`，`set_output()` 调用 `update_target()`。位置、速度、力矩和增益使用相同的槽位顺序。

| 踝坐标 | 同侧 pitch 槽位 | 同侧 roll 槽位 | 踝轴默认增益 |
| --- | --- | --- | --- |
| `Joint` | 俯仰关节 | 横滚关节 | 使用关节默认增益 |
| `Motor` | L 电机 | R 电机 | 每轴 `kp=50`、`kd=1.2`，可通过 `JointTarget` 覆盖 |

Motor 模型使用装机方向修正后的电机坐标。SDK 负责左右脚的槽位换序与方向转换，其他关节保持原样。训练张量仍需按训练顺序映射到上述槽位。模型的默认姿态也要使用对应坐标。

`Robot::feedback().joints`、`Robot::update_target()`、站姿和回位始终使用关节坐标。自行运行推理并直接输出全部原始电机目标时，使用 `Robot::update_motor_target()`。两种电机目标均沿用已有控制周期、目标超时和实际关节反馈保护，不发布到关节目标话题。

#### 关节布局和限位

`Robot` 初始化时从电机驱动读取已启用的关节名称、顺序、装机方向与安全限位。OpenBridge 的并联踝按固定关节名自动识别配对（左踝 `left_ankle_pitch_joint` + `left_ankle_roll_joint`，右踝 `right_ankle_pitch_joint` + `right_ankle_roll_joint`）：同侧两个关节均启用时自动接入并联解算，只启用其中一个会拒绝初始化；若改用其他自定义关节名则按独立直驱轴处理。

解算后的踝关节限位默认使用 MCU Driver 返回的 `GetMotorLayout`。SDK 应用可在 TOML 的 `[control]` 中为左右脚指定更小的俯仰或横滚限位，使用有限正弧度值。未填写的轴沿用驱动返回的范围。

```toml
[control]
# ankle_pitch_limit_rad = 0.6
# ankle_roll_limit_rad = 0.4
```

`model()` 和 `query_motor_layout()` 取应用显式配置与驱动关节范围的交集。站姿、`move_to()` 和实际关节反馈均按该范围检查。驱动独立检查每台电机的输出轴角度。单轴极值不能任意组合。

SDK 内置标准 21 关节的刚度和阻尼增益。应用配置中的 `[gains]` 可按关节名覆盖（并校验不超过驱动 `max_kp`/`max_kd`）。`JointVector` 的长度为 `robot.joint_count()`，按 `robot.joint_names()` 顺序填充；模型可用自己的训练顺序，通过 `resolve_model_joints(robot.model(), training_joints)` 映射到驱动槽位。

#### 站立复位的自碰撞检查

SDK 默认关闭自碰撞检查。单独设置 `urdf` 时只校验运动学模型与当前关节布局是否匹配。要检查复位路径，在 `Options.config` 指定的 TOML 中同时设置以下两项。相对路径从 TOML 所在目录解析。

```toml
[robot]
urdf = "../description/mini3.urdf"
self_collision_check = true
```

- URDF 的可动关节名须与驱动布局一致。按关节名绑定，使用驱动下发的有效限位。
- 在各连杆的 `<collision>` 中描述球、盒、圆柱或凸 OBJ。网格路径相对 URDF 文件解析。每个 OBJ 按顶点凸包计算，凹形部件可拆成多个凸碰撞体。仅有 `<visual>` 的连杆不参与检测。开发模式启用检查时，缺少网格、没有可检测的运动部件对或布局不匹配会导致初始化失败。
- 同一刚体内部不检查。默认检查其余碰撞体，非相邻部件间保留 1 mm 间隙。随附模型用可选的 `<disable_collisions link1="..." link2="..."/>` 标记跨一个关节的固定装配接触，用 `<link_order link1="..." link2="..." axis="0 1 0"/>` 限制两个连杆原点沿根坐标系指定方向的次序。普通 URDF 不要求这些扩展。

`reset_joints()` 与 `reset_joints_async()` 会先检查从当前反馈到站姿的五次多项式轨迹。直达受阻时尝试一个中间姿态，两个分段都通过后才执行。执行中继续检查反馈和目标。无法规划时，同步调用抛出异常，异步任务通过 `wait().message` 返回失败原因。

检测采用离散采样，只覆盖已描述的机身自碰撞，不判断环境障碍、地面接触或动态稳定性，不自动作用于 `move_to()` 或自定义模型输出。

#### 全身正运动学（FK）

`<open_bridge/kinematics.hpp>` 提供 `Kinematics`。可以加载 URDF 文件，也可以用 `Kinematics::from_urdf(xml)` 直接传入 XML 字符串。支持固定、旋转、连续旋转和移动关节，不需要网格文件。

```cpp
auto fk = open_bridge::sdk::Kinematics::from_urdf_file(
    "/root/open_bridge/open_bridge_robot/description/mini3.urdf");
fk.bind(robot.model());  // 只需绑定一次，按关节名匹配反馈顺序
fk.update(robot.feedback().joints.position);
auto elbow = fk.pose("left_elbow_pitch_link");
double gap = fk.distance("left_ankle_roll_link", "right_ankle_roll_link");
```

离线计算无需创建 `Robot`。不调用 `bind()` 时，按 URDF 中可动关节的声明顺序提供关节值，角度用弧度，位移用米。踝关节传入解算后的关节角。`pose()` 返回相对根连杆的位置（米）和四元数（w、x、y、z）。`distance()` 计算两个连杆原点的距离（米），不能用作表面间隙。

### 4.5 安全边界与必读须知

从使能空闲状态调用 `reset_joints()` 或 `reset_joints_async()` 时，若关节越过软限位但未触及硬限位，SDK 先让越界关节低速回撤。反馈回到限内且回撤速度降下来后，再从实测姿态开始站立轨迹。回撤阶段限时 1 秒。使能空闲时间不计入回撤时长。普通 `move_to()` 和 `start_control()` 仍要求起始关节位置在限内。Driver 独立检查电机轴，单独的轴越界不会启动 SDK 的关节回撤。

1. **控制周期与目标有效期**。SDK 按 `[control].hz` 定时发送，默认和上限均为 500 Hz。同一周期多次调用 `update_target()` 或 `update_motor_target()` 时只取最新有效目标。没有新目标时沿用上一目标，重复发送不会延长其有效期。目标过期（默认 200 ms）后控制器自动回到空闲状态，需再次调用 `start_control()` 才能恢复。
2. **反馈保护**。使能、卸力和主动控制期间，关节越界达到 5° 当帧触发保护。主动控制下，同侧连续越界达到 1 秒也会触发保护。关节控制时，SDK 在并联踝解算前分别减小接近限位的 Pitch 和 Roll 向外驱动力。Driver 在发送前按各轴限位约束 MIT5，保留阻尼和回程指令。触发保护时 SDK 撤销目标、请求失能并锁存 `status().motion.fault`。电机硬件错误、反馈超时及并联解算异常不受这段计时影响。详见[设备状态](status.md)。
3. **故障不自动恢复**：读到 `status().motion.fault == true` 后，请先排查原因并完成失能确认，再由用户显式重新使能，切勿在循环中自动重试 `enable_motors()`。
4. **模型停机后仍保持使能**。`model->stop()` 仅撤销该模型的输出，后台保活周期继续运行。退出程序前需依次调用 `model->stop()` → `robot.stop_control()` → `robot.disable_motors()`。
5. **时间戳语义**：`SampleInfo.stamp_ns` 为源发布时间（Unix 纳秒），`SampleInfo.sample_ns` 为本机单调时钟纳秒；判断是否可用请直接检查 `sample.fresh` 与 `joy.connected`，勿跨主机直接比较单调时钟。
6. **严禁双控**：同一台机器人同时只能运行一个主动控制程序（切到电脑远程开发前，请通过控制台切至 `remote_development`）。

---

## 5. 语音与音频

* **机器人模式要求**：**不区分运行模式**（`standard` / `development` / `remote_development` 均可使用），只需机器人端 `audio` 节点处于运行状态。
* **参考示例工程**：[`apps/audio_demo`](../apps/audio_demo/README.md)。`audio_demo` 演示唤醒、VAD、听写和录放，`audio_mix_demo` 演示背景音乐、语音和 PCM 叠加。
* **详细开发文档**：音频流格式、回声消除、Redis 发布开关及完整示例见 [音频开发指南](audio.md)。

### 5.1 `Audio` 接口速查（`open_bridge/audio.hpp`）

| 分类 | 接口与说明 |
| :--- | :--- |
| **构造初始化** | `Audio(const AudioOptions&)`<br>`Audio(Robot&)` / `Audio(Robot&, rpc_timeout)`<br>独立语音程序用 `Audio(AudioOptions)`；开发或远程开发程序可用 `Audio(Robot&)` 复用已有的 `Robot` 节点 |
| **状态与音量** | `status()` / `vad_state()` / `mic_raw_info()`<br>`volume()` / `set_volume(uint8_t percent)`<br>查询麦克风/扬声器设备状态、最近 VAD 事件、四路原始流格式与音量（0–100） |
| **播放控制** | `speak(speed, [mode,] format, ...)`<br>`play_file(path, mode)` / `play_url(url, mode)`<br>`pause(id)` / `resume(id)` / `stop(id)`<br>播放 TTS、文件或 URL。`mode` 默认 `Normal`，可选 `Mix` 叠加或 `Duck` 叠加时降低主轨音量。 |
| **PCM 播放** | `play_pcm(...)` / `play_pcm_bytes(...)`<br>`open_pcm_stream(format, mode)`<br>播放 PCM 片段（最长 60 s）或连续流。支持 16/24 kHz 单声道和 48 kHz 双声道 S16LE。 |
| **事件回调** | `on_mic_pcm` / `on_mic_raw_pcm` / `on_mic_raw_info`<br>`on_mic_text` / `on_vad` / `on_wake`<br>`on_status` / `on_volume` / `on_playback_state`<br>高带宽通道（`mic_pcm` / `mic_raw_pcm` / `mic_text` / `mic_wake`）仅在注册回调后按需订阅，传空回调即退订 |

## 6. VR 观测

链接 `open_bridge::sdk_vr`，包含 `<open_bridge/vr.hpp>`。只读观测可使用独立的 `Vr`。已有运控对象时可构造 `Vr vr(robot)` 复用通信节点，并让 `Robot` 的生命周期覆盖 `Vr`。

| 想了解的内容 | 接口 | 读取条件 |
| --- | --- | --- |
| 24 个关节的位置与朝向 | `body()`、`on_body()` | 逐个检查 `position_valid()`、`orientation_valid()` |
| 头显与双手柄位姿 | `head_pose()`、`left_pose()`、`right_pose()` | 首次读取时订阅，等到有有效数据再使用 |
| 摇杆、扳机与按键 | `left_joy()`、`right_joy()` | 先检查对应轴和按键的有效掩码 |
| 网关连接与网络质量 | `status()`、`on_status()` | 先检查 `connected`，读往返时延前检查 `rtt_valid` |

标准模式下，用 `RobotClient::vr_teleop_state()` 判断整机是否已进入遥操。头显连接成功时，整机仍可能处于空闲或准备阶段。详见 [VR 数据有效性](vr.md#数据有效性)。

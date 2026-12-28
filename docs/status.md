# SDK 状态、诊断与错误说明

用户通过 `robot.status()` 读取设备状态和当前进程的 Motion 故障，通过 `robot.diagnostics()` 读取实时控制/反馈诊断指标，通过异常获取同步调用失败与后台模型执行错误。所有查询均返回线程安全的快照，不发送请求、不清除错误、不改变电机状态。

## 1. 读取状态与事件回调

```cpp
const auto s = robot.status();

if (s.motor.boot_id != 0 &&
    s.motor.fault != open_bridge::sdk::MotorFault::None) {
    std::cerr << "motor: " << s.motor.message << '\n';
}
if (s.motion.fault) {
    std::cerr << "motion: " << s.motion.message << '\n';
}
```

也可以通过 `robot.on_status()` 注册状态变化回调（SDK 在内部锁外派发，避免轮询刷屏）：

```cpp
robot.on_status([](const open_bridge::sdk::DeviceStatus& s) {
    if (s.motion.fault) {
        std::cerr << "motion fault: " << s.motion.message << '\n';
    }
});
```

| 字段 | 内容 |
| :--- | :--- |
| `s.motor` | 最近收到的电机驱动状态、供电状态、会话/使能轮次、在线与反馈掩码、故障码及说明 |
| `s.imu` | 最近收到的 IMU 驱动状态、接收异常及帧统计 |
| `s.joy` | 最近收到的遥控器连接状态和设备错误 |
| `s.motion` | 当前 SDK 进程内的 Layer-01 保护状态和目标执行开关 |

各设备的 `boot_id == 0` 表示尚未收到该设备状态。默认的 `fault == 0` 不能证明设备已经正常连接。设备状态按变化更新。判断数据是否可用时，检查 `robot.feedback()` 中 `motor`、`joints`、`imu` 的 `sample.received` 和 `sample.fresh`，以及 `joy.connected`。

`Mode::Development` 和 `Mode::RemoteDevelopment` 使用同一套查询接口。远程运行时，`s.motion` 反映电脑上当前 SDK 实例的保护状态。

## 2. Motion 保护错误

| 字段 | 含义 |
| :--- | :--- |
| `motion.fault` | Motion 已触发并锁存故障状态 |
| `motion.driver_fault` | 本次故障由电机驱动报告的故障触发；结合 `s.motor` 查看驱动详情 |
| `motion.targets_enabled` | 目标执行门是否开启；不表示电机已使能、正在运动或全部数据有效 |
| `motion.message` | 故障说明，包含关节索引、实际值等上下文；无故障时为空 |

常见说明（用于诊断，不建议按固定字符串解析）：

| 说明示例 | 含义与检查方向 |
| :--- | :--- |
| `joint_position_limit joint=... actual_rad=...` | 实际关节反馈超出配置安全范围；检查姿态、标零、方向和配置 |
| `invalid_joint_position ...` | 实际关节位置包含 NaN/Inf |
| `joint feedback unavailable: ...` | 电机反馈无法转换为有效关节反馈，例如踝关节正解不收敛或雅可比奇异 |
| `motor output/kinematics failed: ...` | 执行目标转换产生无效电机输出，后缀文字说明具体原因 |
| `motor feedback stale/offline` | 电机反馈缺失或超时 |
| `motor error index=... code=...` | 收到指定电机的硬件错误码 |
| `driver reported fault` | 驱动已报告故障，查看 `s.motor.fault` / `message` / `errors` |
| `motor control publication failed` | 控制包发送失败 |
| `motor execution session ended unexpectedly` | 执行中的驱动会话意外结束或被外部接管 |

使能执行期间触发 Motion 故障后，SDK 会立即撤销目标并在电机处于活动状态时异步请求保护性失能。状态查询不会清除故障；恢复需先排查原因并完成失能确认，再由应用显式重新使能（切勿循环自动重试）。重新使能成功后 `fault=false`、`message` 为空，旧目标不会自动恢复。

保护性失能等待期间继续发送零增益保活；若请求失败，Motion 停止保活并由驱动心跳看门狗触发 RESET，同时保持 `motion.fault` 锁存。

模型提交的关节目标不会因超出关节位置范围而被裁剪或单独判定“不可达”，踝关节通过实际姿态雅可比将目标误差转换为电机力矩。并联踝的关节限位来自驱动 Layout。SDK 应用在 TOML 里显式指定的角度限制只能收紧该范围。在关节模式下，SDK 对踝关节的 Pitch、Roll 分别限制向外驱动力。Driver 对所有电机按轴限位执行同方向的限制。过渡区宽度为 1° 加一个控制周期的向外行程，最多为配置行程的一半。USB MIT12 仍携带由驱动 `torque_limit` 换算的电流上限。

使能、卸力和主动控制期间，实际关节反馈达到 `model()` 有效限位外 5° 时，当帧触发保护。进入复位、保持或控制后，从每个关节首个越界反馈开始计时。同侧连续越界达到 1 秒时触发保护。回到限内或退出主动控制后重新计时，主动模式之间切换保留计时。

## 3. 设备状态与枚举定义

`PreRun = 99` 表示开机自检或预运行。电机、IMU、遥控器和 `RobotClient::robot_state()` 可返回该状态。预运行期间禁止使能和主动运动。

### 电机（`open_bridge::sdk::MotorStatus`）

`motor.mode` 类型为 `open_bridge::sdk::MotorMode`：

| 值 | 枚举名 | 含义 | 值 | 枚举名 | 含义 |
| :---: | :--- | :--- | :---: | :--- | :--- |
| 0 | `Disabled` | 失能 | 6 | `Enabling` | 使能中 |
| 1 | `Enabled` | 已使能，未执行目标 | 7 | `PoweredOff` | 断电 |
| 2 | `Resetting` | 回位中 | 8 | `PoweringOn` | 上电中 |
| 3 | `Holding` | 保持 | 9 | `PoweringOff` | 断电中 |
| 4 | `Controlling` | 执行目标中 | 10 | `Disabling` | 失能中 |
| 5 | `Fault` | 故障 | 99 | `PreRun` | 开机自检 / 预运行 |

- `motor.power`（`open_bridge::sdk::PowerState`）：`Unknown = 0`、`Off = 1`、`On = 2`。
- `motor.local_override`（`open_bridge::sdk::LocalOverride`）：`None = 0`、`Disable = 1`（本地失能）、`PowerOff = 2`（本地断电）。
- `motor.fault`（`open_bridge::sdk::MotorFault`）：

| 值 | 枚举名 | 主要检查项 |
| :---: | :--- | :--- |
| 0 | `None` | 当前无驱动故障（仍须检查 `boot_id` 与数据新鲜度） |
| 1 | `Hardware` | 硬件或通信异常，查看 `message` 与 `errors[]` |
| 2 | `Offline` | 使能或执行期间缺少电机反馈，检查通道、ID 与线束 |
| 3 | `HeartbeatTimeout` | 驱动未及时收到有效控制/保活包 |
| 4 | `InvalidCommand` | 控制包内容不合法，查看 `message` |

- `motor.errors[i]`：第 `i` 台电机协议返回的原始错误码，仅 `[0, motor.motor_count)` 有效，顺序与 `feedback().motor` 一致。
- `online_mask` / `feedback_mask`：按电机索引逐位表示状态。失能时 `online_mask` 为 0 属正常现象；掩码不替代 `feedback().motor.sample.fresh` 检查。

### IMU（`open_bridge::sdk::ImuStatus`）

- `imu.state`（`open_bridge::sdk::ImuDriverState`）取值为 `Starting = 0`、`Ready = 1`、`Timeout = 2`、`Fault = 3`、`Stopped = 4`、`PreRun = 99`。
- `imu.fault`：`0` 无错误、`1` 有效数据超时、`2` 驱动异常；`valid_frames` / `invalid_frames` / `timeouts` 为统计快照。

### 遥控器（`open_bridge::sdk::JoyStatus`）

- `joy.state`（`open_bridge::sdk::JoyDriverState`）取值为 `Disconnected = 0`、`Connected = 1`、`Fault = 2`、`PreRun = 99`。
- `joy.fault`：设备错误的 `errno`（0 表示无错误）。判断遥控数据是否断流仍须检查 `robot.feedback().joy.connected`。

## 4. 实时运行诊断 `robot.diagnostics()`

`open_bridge::sdk::Diagnostics` 提供比 `status()` 更细粒度的运行统计，适合记录监控摘要或排查丢帧/节拍问题：

| 字段 | 说明 |
| :--- | :--- |
| `control_mode` / `control_message` | 控制器模式（`idle`、`manual`、`hold`、`reset`）与附加说明 |
| `control_ticks` / `published_commands` / `last_publish_ns` | 运控周期计数、已发布控制包计数及最近发布单调时刻 |
| `feedback_sequence` / `imu_sequence` | 最近收到的完整电机反馈序号与 IMU 序号 |
| `motor_count` / `online_mask` / `feedback_mask` | 电机数量、在线掩码和反馈掩码。第 `i` 位对应第 `i` 台电机 |
| `mapping_valid` / `feedback_valid` / `owns_session` | 关节解算是否有效、电机反馈有效标记、是否持有当前使能会话 |
| `motor_sample_ns[]` / `motor_errors[]` | 逐电机采样单调时刻与原始错误码（前 `motor_count` 项有效） |

`feedback_valid` 只反映最近一次更新的有效标记。即使该值为真，反馈也可能已经过期。判断电机反馈是否仍然新鲜，请读取 `robot.feedback().motor.sample.fresh`。

`idle` 表示控制器当前没有执行目标。判断电机是否使能请读取 `robot.status().motor.mode`。旧代码若比较 `control_mode` 字符串，请将 `"damping"` 改为 `"idle"`。

## 5. 调用异常与模型后台异常

- 同步调用失败（如使能失败、服务不可用、目标参数非法）会直接抛出 `std::exception`。
- `update_target()` 正常返回表示最新目标已更新。后台控制线程每个周期只取最新有效目标解算和发送。底层保护故障通过 `status().motion` 获取。
- 模型推理、`set_input()`、`set_output()` 或后台控制线程抛出的异常会保存在内部，通过 `robot.rethrow_if_failed()`（或单独调用 `model->rethrow_if_failed()`）重新抛出，不会消耗异常状态；`robot.wait()` 内部会自动轮询该检查。

```cpp
try {
    robot.rethrow_if_failed();
} catch (const std::exception& e) {
    std::cerr << "SDK/model: " << e.what() << '\n';
    // 停止业务策略，走统一退出或安全恢复流程
}

const auto motion = robot.status().motion;
if (motion.fault) {
    std::cerr << "Motion: " << motion.message << '\n';
}
```

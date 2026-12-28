# VR 观测

VR 网关运行时，三种模式都可以读取观测数据。C++ 应用链接 `open_bridge::sdk_vr`。本机可直接创建 `Vr`，局域网客户端通过 `VrOptions::interfaces` 指定网卡。与 `RobotClient` 同进程时使用相同的网卡和命名空间。已有 `Robot` 时可用 `Vr vr(robot)` 复用其节点，先销毁 `Vr`。

## 读取人体数据

例如，读取左手腕相对地面的高度（米）。在接收期间保持 `vr` 对象存活。

```cpp
#include <open_bridge/vr.hpp>
using namespace open_bridge::sdk;

std::optional<double> left_wrist_height(const Vr& vr) {
    const auto frame = vr.body();
    if (!frame || !frame->position_valid(VrJoint::LeftWrist)) {
        return std::nullopt;
    }
    return frame->joint(VrJoint::LeftWrist).position.z;
}
```

构造时订阅人体和状态。可通过 `body()`、`status()` 读取最近数据，或用 `on_body`、`on_status` 注册短回调。传入空函数可取消通知。头显和左右手柄的五路话题各自在首次读取时订阅。

## 数据有效性

尚未收到样本、没有匹配的发布者或样本过期时，读取方法返回 `std::nullopt`。有效期从 SDK 在本机收到数据时算起。

| 读取方法 | 有效期 | 读取后检查 |
|---|---|---|
| `status()` | 1 s | `state` 为 0（断开）、1（已连接）或 99（开机自检 / 预运行）。断开时仍可收到状态，连接情况看 `connected`。 |
| `body()` | 300 ms | 即使有帧，`tracking` 也可能为假。分别用 `position_valid()`、`orientation_valid()` 检查对应关节。 |
| `head_pose()`、`left_pose()`、`right_pose()` | 300 ms | 还要求连接状态有效且对应设备正在跟踪。 |
| `left_joy()`、`right_joy()` | 300 ms | 还要求连接状态有效。读取 `axes[i]`、`buttons[i]` 前分别检查 `axes_valid_mask`、`buttons_valid_mask` 的第 `i` 位。 |

人体与设备独立采样。坐标系为右手系 `vr_floor`，Z 向上。24 个关节的索引和掩码位见 [`VrJoint`](../include/open_bridge/vr.hpp)。时间戳 `stamp_ns` 使用网关 Unix 时间，`capture_time_ns` 和 `receive_mono_ns` 分属头显与网关的单调时钟，不能直接相减计算时延。读取 `rtt_ms` 前先确认 `status()` 有值且 `rtt_valid` 为真。

## ROS 2 话题

自定义消息包 `open_bridge_vr_msgs` 的构建方法和各话题 QoS 分别见[消息包构建步骤](ros2_api.md#如何查看完整消息服务格式)和 [VR 话题配置](ros2_api.md#4-vr-观测)。上表的有效期由 C++ SDK 检查，直接订阅 ROS 2 话题时需自行检查数据时效。

| DDS LAN 话题与 SDK 方法 | ROS 2 类型 |
| --- | --- |
| `/open_bridge/vr/body`<br>`body()` | [`open_bridge_vr_msgs/msg/BodyFrame`](../ros2/open_bridge_vr_msgs/msg/BodyFrame.msg) |
| `/open_bridge/vr/status`<br>`status()` | [`open_bridge_vr_msgs/msg/VrStatus`](../ros2/open_bridge_vr_msgs/msg/VrStatus.msg) |
| `/open_bridge/vr/head/pose`<br>`head_pose()` | `geometry_msgs/msg/PoseStamped` |
| `/open_bridge/vr/left/pose`<br>`left_pose()` | `geometry_msgs/msg/PoseStamped` |
| `/open_bridge/vr/right/pose`<br>`right_pose()` | `geometry_msgs/msg/PoseStamped` |
| `/open_bridge/vr/left/joy`<br>`left_joy()` | `sensor_msgs/msg/Joy` |
| `/open_bridge/vr/right/joy`<br>`right_joy()` | `sensor_msgs/msg/Joy` |

在 `standard` 模式下，`RobotClient::vr_teleop_state()` 读取 `/vr_teleop_state` 的空闲、准备、遥操、回站阶段。未收到阶段消息或没有匹配的发布者时返回空值。`RobotStrategy::VrTeleop` 对应策略 6。

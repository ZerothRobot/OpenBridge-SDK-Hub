# OpenBridge Deploy 开发指南

**简体中文** | [English](README.en.md)

Deploy 是 OpenBridge SDK 的独立 Walk 应用示例，在 Git 仓库中位于 `apps/deploy/`。同一份代码可以在 x86 电脑上通过网线运行，也可以交叉编译后部署到机器人本机。ROS 2 可用于观察数据。

## 1. 目录

```text
apps/deploy/
├── include/deploy_app/             # Walk 模型接口
├── src/models/                     # 输入观测与输出关节目标的适配
├── src/application.cpp             # 遥控器和操作指令的处理
├── config/deploy.toml              # 网卡、运控频率、站姿和模型配置
├── description/                    # 复位检查用的 URDF 和 5 个 OBJ
├── models/walk/98_01.onnx          # 示例模型
├── packaging/                      # DEB 打包配置
└── scripts/start_deploy.sh         # 机器人端启动脚本
```

## 2. 开发环境与依赖

开发电脑使用 Ubuntu 22.04 或更新版本，GCC/G++ 11 或更新版本。

```bash
sudo apt update
sudo apt install -y build-essential cmake make pkg-config
```

SDK 已包含完整的 `apps/deploy/` 示例和碰撞模型，解压后可直接构建。

开发依赖及许可位于 SDK 的 `dependencies/`。CMake 按目标架构选择依赖。默认示例模型位于 `apps/deploy/models/walk/98_01.onnx`。

交叉编译到机器人前，在开发电脑安装标准 AArch64 工具链。

```bash
sudo apt install -y \
    gcc-aarch64-linux-gnu \
    g++-aarch64-linux-gnu \
    binutils-aarch64-linux-gnu \
    libc6-dev-arm64-cross \
    cmake make build-essential pkg-config

aarch64-linux-gnu-g++ -dumpmachine
```

## 3. 选择机器人的运行模式

| 机器人模式 | 启动配置 | Deploy 参数 | 用法 |
| --- | --- | --- | --- |
| `standard` | `launch.standard.toml` | — | 运行机器人的产品功能 |
| `development` | `launch.development.toml` | `--mode development` | 将用户程序安装到机器人本机 |
| `remote` | `launch.remote.toml` | `--mode remote_development` | 在 x86 电脑上运行用户程序，经网线控制机器人 |

先支撑机器人、确认失能并退出先前的控制程序。在控制台「配置中心 → 运行模式」切换，等待业务服务重启并核对模式。也可在机器人上以 root 切换启动配置，下例切到远程开发。

```bash
cd /etc/open_bridge
ln -sfn launch.remote.toml launch.toml
systemctl restart open_bridge_robot.service
readlink -f /etc/open_bridge/launch.toml
systemctl status open_bridge_robot.service --no-pager
```

`development` 根据系统时间检查指令发布时间。程序和驱动运行在同一主机时共用时钟。若在已对时的外部主机使用该模式，驱动同样校验发布时间。`remote_development` 以机器人收到指令的本地时间判断新鲜度，电脑和机器人无需对时。SDK 自动填写指令所需的时间信息。

## 4. 在 x86 电脑运行

机器人切到 `remote`。用 `ip -br addr` 查看电脑连接机器人的网卡名称，并修改电脑上的 `apps/deploy/config/deploy.toml`。

```toml
[dds]
interfaces = ["enp3s0"]
```

以下命令在 SDK 根目录执行。

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_DEPLOY=ON
cmake --build build-x86 -j"$(nproc)"
./build-x86/apps/deploy/deploy --config apps/deploy/config/deploy.toml \
  --mode remote_development
```

程序启动后等待遥控器操作。

如果已将 x86 SDK 安装到 `sdk_prefix`，可在 Deploy 示例目录使用已安装的 SDK 构建。将 `sdk_deps` 指向 SDK 源码中的 `dependencies/`。

```bash
sdk_prefix=/path/to/installed/openbridge_sdk
sdk_deps=/path/to/openbridge_sdk/dependencies
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$sdk_prefix;$sdk_deps/x86/open_bridge_comms" \
  -DVEXIS_SDK_ROOT="$sdk_deps/x86/vexis" \
  -DOPEN_BRIDGE_TOML_INCLUDE_DIR="$sdk_deps/common/toml/include"
cmake --build build-x86 -j"$(nproc)"
./build-x86/deploy --config config/deploy.toml --mode remote_development
```

## 5. 部署到机器人本机

在开发电脑的 SDK 根目录交叉编译并生成 DEB。此打包方式从 `/opt/vexis-aarch64` 和 `/opt/vexis-open-bridge-comms-aarch64` 读取开发依赖。Deploy、SDK 和 Comms 使用 0.11.0，Vexis 使用 0.11.0。将 `ROBOT_IP` 替换为实际地址。

```bash
cmake -S . -B build-aarch64 \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON \
  -DOPEN_BRIDGE_PACKAGE_APP=deploy \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-aarch64 --target package -j"$(nproc)"
scp build-aarch64/open-bridge-deploy-aarch64.v0.11.0.arm64.deb \
  root@ROBOT_IP:/root/open_bridge/
```

机器人切到开发模式（`development`）。默认启动配置会拉起驱动，用户程序需另行启动。更新前先承托机器人、确认失能并退出旧程序。以下命令在机器人上以 root 执行。

```bash
apt install --reinstall \
  /root/open_bridge/open-bridge-deploy-aarch64.v0.11.0.arm64.deb
/root/open_bridge/deploy/start_deploy.sh --mode development
```

启动脚本读取 `/root/open_bridge/deploy/config/deploy.toml`。首次运行前核对网卡、站姿和关节配置。重装会保留已有配置，修改后重新启动该程序即可。

首次安装默认启用复位自碰撞检查。升级保留现有配置。旧配置要启用检查，在 `config/deploy.toml` 中设置以下两项。

```toml
[robot]
urdf = "../description/mini3.urdf"
self_collision_check = true
```

相对路径从配置文件所在目录解析。请保留整个 `description/` 目录，包括 URDF 及其引用的 5 个碰撞 OBJ。切换自定义机构时，URDF 的可动关节须与驱动布局匹配。单独填写 `urdf` 不开启检查。启用后，缺失碰撞资源或布局不匹配会阻止启动。找不到可行复位路径时请调整姿态后再试。

## 6. 操作 Walk 示例

遥控器连接到机器人。两个开发模式都使用下列按键。依次完成使能、站立和 Walk，每步完成后再进行下一步。

| DF39 按键 | 动作 |
| --- | --- |
| `L1 + X` | 请求使能。运行中按下时，机器人本地执行失能并锁存 |
| `L1 + A` | 从已使能状态或 Walk 平滑回站姿 |
| `L1 + B` | 切换站立与 Walk |
| `-` | 机器人本地断电 |
| `+` | 上电并解除本地停止锁存，电机保持失能 |
| 摇杆与扳机 | 设置 Walk 前后、左右和转向速度 |

直接运行时，`--model FILE.onnx` 可临时指定模型。`--walk` 会自动使能、站立并运行零速度 Walk。`--duration SECONDS` 在交互模式下限制进程运行时长，与 `--walk` 一起使用时限制推理运行时长。

启用检查后，SDK 在复位前检查路径，必要时尝试绕行，复位中继续检查关节反馈。无法规划时终端会显示原因。交互模式下若从 Walk 请求复位且规划被拒绝，原策略继续运行。检查范围只包括机器人自身，请保持周围净空。

进入 Walk 时，终端显示控制模式、反馈序号和有效电机掩码。可选参数 `--handover` 开启 200 ms 站姿到 Walk 的过渡，`--hermite` 开启相邻模型目标之间的 Hermite 插值。两项默认关闭，可单独测试。

## 7. 接入自定义模型

用 `src/models/walk.cpp` 和 `src/models/detail/walk_policy.cpp` 作为参考，继承 `open_bridge::sdk::Model`，用 `bind_input()` 和 `bind_output()` 绑定模型张量。在每次推理的 `set_input()` 中整理实时反馈，在 `set_output()` 中根据模型输出调用 `update_target()`。通过 `start(hz)` 设定推理频率，调用 `stop()` 停止推理。

在 `config/deploy.toml` 的 `[walk].model_path` 设置模型路径。相对路径以 `models/` 为基准，也可填写绝对路径。`[walk].joints` 和 `[walk].default_position` 按模型训练顺序排列。`[stand.position]` 按关节名设置站姿，单位为 rad。SDK 启动时从电机驱动读取有效关节和能力，站姿应用于已启用关节，未配置的有效关节使用 `0 rad`。

内置 Walk 需要模型定义的 21 个关节。调试单电机或局部机构时，在电机驱动配置中选择有效电机，通过 SDK 按实际关节集合下发目标。关节坐标和原始电机坐标的区别见 SDK 的 `docs/sdk_guide.md`。

## 8. 使用 ROS 2 查看数据

| Topic | ROS 2 消息 | 数据 |
| --- | --- | --- |
| `/open_bridge/imu/data` | `sensor_msgs/msg/Imu` | 姿态、角速度和线加速度 |
| `/open_bridge/motor/feedback` | `sensor_msgs/msg/JointState` | 解算前的电机反馈 |
| `/open_bridge/motor/target` | `sensor_msgs/msg/JointState` | 解算后下发的电机目标 |
| `/open_bridge/joint/feedback` | `sensor_msgs/msg/JointState` | 解算后的物理关节反馈 |
| `/open_bridge/joint/target` | `sensor_msgs/msg/JointState` | 解算前的物理关节目标 |
| `/open_bridge/joy` | `sensor_msgs/msg/Joy` | 遥控器数据 |

```bash
source /opt/ros/humble/setup.bash
export RMW_IMPLEMENTATION=rmw_fastrtps_cpp
export ROS_DOMAIN_ID=0
export ROS_LOCALHOST_ONLY=0

ros2 topic list -t
ros2 topic echo /open_bridge/imu/data sensor_msgs/msg/Imu \
  --once --qos-reliability best_effort
ros2 topic echo /open_bridge/joint/feedback sensor_msgs/msg/JointState \
  --once --qos-reliability best_effort
```

SDK 通过 `robot.status()` 提供设备状态和错误信息。状态及错误说明见 SDK 的 `docs/status.md`。

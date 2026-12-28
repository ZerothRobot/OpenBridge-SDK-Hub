# OpenBridge Deploy

[简体中文](README.md) | **English**

Deploy is a standalone example of the Walk policy in the OpenBridge SDK. Run it on an x86 PC connected to the robot over Ethernet, or cross-compile the same code for the robot. You can monitor the robot with ROS 2 in either mode.

## 1. Project layout

```text
apps/deploy/
├── include/deploy_app/             # Walk model interface
├── src/models/                     # Observations and joint targets
├── src/application.cpp             # Controller input and commands
├── config/deploy.toml              # Network, rate, stance and model
├── description/                    # URDF and five OBJ collision meshes
├── models/walk/98_01.onnx          # Example model
├── packaging/                      # Debian package configuration
└── scripts/start_deploy.sh         # Startup script for the robot
```

## 2. Set up the development PC

Use Ubuntu 22.04 or later and GCC/G++ 11 or later.

```bash
sudo apt update
sudo apt install -y build-essential cmake make pkg-config
```

The SDK includes the complete Deploy example, collision meshes and default model at `apps/deploy/models/walk/98_01.onnx`. CMake selects the dependencies for your target architecture from `dependencies/`, which also contains their licenses.

To build for the robot, install the AArch64 cross-compilation toolchain on the development PC.

```bash
sudo apt install -y \
    gcc-aarch64-linux-gnu \
    g++-aarch64-linux-gnu \
    binutils-aarch64-linux-gnu \
    libc6-dev-arm64-cross \
    cmake make build-essential pkg-config

aarch64-linux-gnu-g++ -dumpmachine
```

## 3. Select the robot's operating mode

| Robot mode | Launch configuration | Deploy argument | Use |
| --- | --- | --- | --- |
| `standard` | `launch.standard.toml` | — | Run the robot's built-in features |
| `development` | `launch.development.toml` | `--mode development` | Run Deploy on the robot |
| `remote` | `launch.remote.toml` | `--mode remote_development` | Run Deploy on an x86 PC over Ethernet |

**Before changing modes, support the robot, confirm that the motors are disabled and exit the previous control program.** Select the mode in the console under **Configuration Center → Operating Mode** (配置中心 → 运行模式). Wait for the services to restart, then verify the selected mode.

Alternatively, switch the launch configuration as root on the robot. The following commands select remote development.

```bash
cd /etc/open_bridge
ln -sfn launch.remote.toml launch.toml
systemctl restart open_bridge_robot.service
readlink -f /etc/open_bridge/launch.toml
systemctl status open_bridge_robot.service --no-pager
```

The SDK timestamps commands automatically. In `development` mode, the driver checks when the program sent each command. A program running on the robot shares the driver's clock. If you use this mode from another computer, synchronize its clock with the robot's. In `remote_development` mode, the driver uses the robot's local receipt time, so the clocks do not need to be synchronized.

## 4. Run on an x86 PC

Set the robot to `remote`. On the PC, run `ip -br addr` to find the Ethernet interface connected to the robot. Replace `enp3s0` in `apps/deploy/config/deploy.toml` with that interface name.

```toml
[dds]
interfaces = ["enp3s0"]
```

From the SDK root, build and start Deploy.

```bash
cmake -S . -B build-x86 -DCMAKE_BUILD_TYPE=Release \
  -DOPEN_BRIDGE_BUILD_DEPLOY=ON
cmake --build build-x86 -j"$(nproc)"
./build-x86/apps/deploy/deploy --config apps/deploy/config/deploy.toml \
  --mode remote_development
```

Deploy waits for input from the controller paired with the robot.

### Build against an installed SDK

If you have already installed the x86 SDK, run these commands from `apps/deploy/`. Set `sdk_prefix` to the SDK installation directory and `sdk_deps` to the `dependencies/` directory in the SDK source tree.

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

## 5. Run on the robot

### Build and transfer the package

Run these commands from the SDK root on the development PC. The Debian package build uses the development dependencies in `/opt/vexis-aarch64` and `/opt/vexis-open-bridge-comms-aarch64`. Use version 0.11.0 of Deploy, the SDK, Comms and Vexis. Replace `ROBOT_IP` with the robot's IP address.

```bash
cmake -S . -B build-aarch64 \
  -DOPEN_BRIDGE_CROSS_COMPILE_AARCH64=ON \
  -DOPEN_BRIDGE_PACKAGE_APP=deploy \
  -DCMAKE_BUILD_TYPE=Release
cmake --build build-aarch64 --target package -j"$(nproc)"
scp build-aarch64/open-bridge-deploy-aarch64.v0.11.0.arm64.deb \
  root@ROBOT_IP:/root/open_bridge/
```

### Install and start Deploy

Support the robot, confirm that the motors are disabled and exit any previous control program. Switch to `development` mode. The default configuration starts the drivers. Start Deploy separately as root on the robot.

The startup script reads `/root/open_bridge/deploy/config/deploy.toml`. Check the network interface, standing pose and joint settings before starting Deploy for the first time. Reinstallation preserves your configuration. Restart Deploy after editing it.

```bash
apt install --reinstall \
  /root/open_bridge/open-bridge-deploy-aarch64.v0.11.0.arm64.deb
/root/open_bridge/deploy/start_deploy.sh --mode development
```

### Enable self-collision checks

New installations enable self-collision checks by default when the robot returns to its standing pose. Upgrades preserve existing settings. To enable checks in an older configuration, set both entries in `config/deploy.toml`.

```toml
[robot]
urdf = "../description/mini3.urdf"
self_collision_check = true
```

Deploy resolves the URDF path relative to the configuration file. Keep the entire `description/` directory, including the URDF and all five referenced OBJ collision meshes. For a custom mechanism, the movable joints in the URDF must match the driver's joint layout.

Set `self_collision_check` to `true` to activate checks. With checks enabled, missing collision assets or a mismatched joint layout prevent startup. If the planner cannot find a safe path back to the standing pose, adjust the robot's pose before retrying.

## 6. Operate the Walk example

Connect the DF39 controller to the robot. Both development modes use the same controls. Enable the motors, move to the standing pose, then enter Walk. Wait for each step to finish before proceeding.

| DF39 control | Action |
| --- | --- |
| `L1 + X` | Request motor enable. During operation, the robot disables the motors and latches the stop locally. |
| `L1 + A` | Move smoothly to the standing pose from the enabled state or Walk. |
| `L1 + B` | Switch between standing and Walk. |
| `-` | Cut motor power on the robot. |
| `+` | Restore motor power and clear the local stop latch. The motors remain disabled. |
| Sticks and triggers | Set forward, lateral and turning speeds in Walk. |

**Keep the area around the robot clear.** The SDK checks only for collisions between the robot's own parts. When enabled, it checks the planned return to standing, tries an alternate path if necessary and monitors joint feedback throughout the move. The terminal reports planning failures. If the planner rejects a return to standing during interactive operation, **Walk remains active**.

When Walk starts, the terminal shows the control mode, feedback sequence number and active motor mask.

| Command-line option | Effect |
| --- | --- |
| `--model FILE.onnx` | Override the configured model for this run. |
| `--walk` | **Automatically enable the motors, stand up and start Walk** with zero velocity commands. |
| `--duration SECONDS` | Limit the process runtime in interactive mode or the inference time when using `--walk`. |
| `--handover` | Enable a 200 ms transition from standing to Walk. |
| `--hermite` | Enable Hermite interpolation between consecutive model targets. |

The last two options are off by default. You can test them independently.

## 7. Integrate a custom model

Use `src/models/walk.cpp` and `src/models/detail/walk_policy.cpp` as references.

1. Derive your model from `open_bridge::sdk::Model`. Bind the input and output tensors with `bind_input()` and `bind_output()`.
2. In `set_input()`, assemble the latest feedback for each inference step. In `set_output()`, convert the model output to targets and call `update_target()`.
3. Call `start(hz)` at the desired inference rate and `stop()` to stop inference.

Configure the model in `config/deploy.toml`.

| Setting | Description |
| --- | --- |
| `[walk].model_path` | Absolute path or path relative to `models/`. |
| `[walk].joints`, `[walk].default_position` | Joint names and default positions in the order used during training. |
| `[stand.position]` | Standing pose by joint name, in radians. Active joints without a configured value default to `0 rad`. |

At startup, the SDK reads the active joints and their capabilities from the motor driver. The standing pose applies to enabled joints. The bundled Walk model requires all 21 joints it defines.

For a single motor or a partial mechanism, select the active motors in the driver configuration and send SDK targets for the actual joint set. See the [SDK guide (Chinese)](../../docs/sdk_guide.md) for the distinction between joint coordinates and raw motor coordinates.

## 8. Monitor data with ROS 2

| Topic | ROS 2 message | Data |
| --- | --- | --- |
| `/open_bridge/imu/data` | `sensor_msgs/msg/Imu` | Orientation, angular velocity and linear acceleration |
| `/open_bridge/motor/feedback` | `sensor_msgs/msg/JointState` | Raw motor feedback before conversion to joint coordinates |
| `/open_bridge/motor/target` | `sensor_msgs/msg/JointState` | Motor targets after conversion from joint coordinates |
| `/open_bridge/joint/feedback` | `sensor_msgs/msg/JointState` | Physical joint feedback after conversion from motor coordinates |
| `/open_bridge/joint/target` | `sensor_msgs/msg/JointState` | Physical joint targets before conversion to motor coordinates |
| `/open_bridge/joy` | `sensor_msgs/msg/Joy` | Controller input |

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

Use `robot.status()` to read device status and errors through the SDK. See the [status and error reference (Chinese)](../../docs/status.md) for details.

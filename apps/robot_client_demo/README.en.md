# Robot Client Demo

[简体中文](README.md) | **English**

Use this example with a robot in **Standard mode**. It sends keyboard commands through `RobotClient` in OpenBridge SDK 0.11.0. The terminal shows the self-test result, robot state, active strategy, VR teleoperation status, velocity source, and battery level. The `Request` field shows the progress of a request. Check `State` and `Strategy` to confirm the result.

## Build and run

To build the example from the SDK root, enable it explicitly.

```bash
cmake -S . -B build-x86 -DOPEN_BRIDGE_BUILD_ROBOT_CLIENT_DEMO=ON
cmake --build build-x86 --target robot_client_demo -j
```

You can also build the example separately against an installed SDK. The following commands use the bundled x86 dependencies. Adjust the paths to match your installation.

```bash
sdk_root=/path/to/openbridge_sdk
comms="$sdk_root/dependencies/x86/open_bridge_comms"
cmake -S "$sdk_root/apps/robot_client_demo" -B build \
  -DCMAKE_PREFIX_PATH="$sdk_root/install-sdk;$comms" \
  -DVEXIS_SDK_ROOT="$sdk_root/dependencies/x86/vexis"
cmake --build build -j
```

Run the demo in an interactive terminal. For a build from the SDK root, use the command below. Replace `eth0` with the network interface connected to the robot.

```bash
./build-x86/apps/robot_client_demo/robot_client_demo --interface eth0
```

For a standalone build, use `./build/robot_client_demo`. The default interface is `lo`. To set the topic namespace, pass `--namespace NAME`.

## Keyboard controls

**Support the robot and clear the area around it before sending commands.** Key presses take effect immediately without Enter. Exiting the demo does not disable the motors.

| Key | Action |
| --- | --- |
| `Z` | Enable the motors (`enable_motors()`). |
| `X` | Return to standing (`stand()`). The demo first clears any active keyboard velocity command. |
| `C` | Switch to walking (`walk()`). |
| `B` | Request stepping mode (`stride()`). |
| `V` | Clear the keyboard velocity command and disable the motors (`disable_motors()`). |
| `W` / `S` | Move forward / backward (±0.20 m/s). |
| `A` / `D` | Move left / right (±0.15 m/s). |
| `Q` / `E` | Turn left / right (±0.50 rad/s). |
| `Space` | Request zero velocity (`stop_velocity()`) unless the remote controller has priority. |
| `Esc` / `Ctrl+C` | Stop sending velocity commands and exit. |

## Recommended sequence

1. Check that the terminal receives robot state updates. If `State` stays at `waiting` or `unknown`, check the robot in the console before continuing.
2. Press `Z` and wait for `enabled`. Press `X` and wait for `standing`. Press `C` and confirm that `Strategy` shows `walk`.
3. Keep both remote controller sticks centered. Hold a movement key to move. The demo requests zero velocity about 0.3 seconds after the last movement key event. Press `Space` to request zero velocity immediately.
4. Press `X` and wait for `standing`. Confirm that the robot is securely supported before pressing `V`. Wait for `disabled`, then press `Esc` or `Ctrl+C` to exit.

The remote controller takes priority. When you move a stick, the demo stops sending keyboard velocity commands. If the robot is configured to operate without a remote controller, the Redis setting `joy:require_connected` must be `false`.

#pragma once

#include "open_bridge/sdk.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace open_bridge::sdk {

enum class RobotState : std::int32_t {
    Disabled = 0,
    Enabling = 1,
    Enabled = 2,
    Damping = Enabled,  // Legacy name.
    StandingUp = 3,
    Standing = 4,
    StrategyRunning = 5,
    Disabling = 6,
    Fault = 7,
    PoweredOff = 8,
    PoweringOn = 9,
    PoweringOff = 10,
    PreRun = static_cast<std::int32_t>(kPreRunState),
};

enum class RobotStrategy : std::int32_t {
    None = 0,
    Walk = 1,
    Mengguwu = 2,
    Backflip = 3,
    Breaking = 4,
    Stride = 5,
    VrTeleop = 6,
};

enum class VrTeleopState : std::int32_t {
    Idle = 0,
    Preparing = 1,
    Active = 2,
    Returning = 3,
};

enum class VelocitySource : std::int32_t {
    Idle = 0,
    CmdVel = 1,
    Joystick = 2,
    JoystickHold = 3,
    JoystickLatched = 4,
};

struct RobotClientOptions {
    std::vector<std::string> interfaces{"lo"};
    std::string topic_namespace;
    std::chrono::milliseconds rpc_timeout{5000};
};

// High-level LAN client for a robot running the standard application.
class RobotClient {
public:
    explicit RobotClient(const RobotClientOptions& options = {});
    ~RobotClient();
    RobotClient(const RobotClient&) = delete;
    RobotClient& operator=(const RobotClient&) = delete;

    // Returns whether the request was submitted. Use the status methods to observe execution.
    bool power_on();
    bool power_off();
    bool enable_motors();
    bool disable_motors();
    bool stand();
    bool walk();
    bool stride();
    bool mengguwu();
    bool backflip();
    bool breaking();

    // Sends one velocity sample in m/s, m/s and rad/s respectively.
    bool set_velocity(double vx, double vy, double vyaw);
    bool stop_velocity();

    // Latest reported values. Empty until received or when no publisher is matched.
    std::optional<RobotState> robot_state() const;
    std::optional<RobotStrategy> strategy_status() const;
    std::optional<VrTeleopState> vr_teleop_state() const;
    std::optional<VelocitySource> velocity_source() const;
    // Empty if no fresh battery report is available or the publisher is offline.
    std::optional<BatteryState> battery_state() const;

    ActionResult start_control();
    ActionResult stop_control();
    ActionResult reset_joints();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace open_bridge::sdk

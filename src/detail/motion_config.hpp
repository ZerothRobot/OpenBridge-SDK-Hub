#pragma once
#include "detail/motor_protocol.hpp"
#include "detail/position_window.hpp"
#include "open_bridge/internal/standard_robot.hpp"
#include "open_bridge/kinematics.hpp"
#include "open_bridge/robot_model.hpp"
#include "open_bridge/sdk.hpp"
#include "open_bridge_comms/messages.hpp"
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace open_bridge::sdk::internal {

using FixedAxisArray = std::array<double, kMaxMotors>;

// Feedback FK feeds the joint limit check, so resolve the motor residual to roundoff.
inline constexpr double kAnkleFkTolerance = 64.0 * std::numeric_limits<double>::epsilon();

enum class Transport { Shm, Dds, DdsRemote };

enum class DriverOp {
    Enable,
    Disable,
    PowerOn,
    PowerOff,
    ReadParameter,
    WriteParameter,
    ResetDevice
};

struct Reply {
    bool success{};
    std::string message;
    std::uint32_t parameter_value{};
    bool parameter_valid{};
};

// Fixed-capacity internal structs keep the 500 Hz control path allocation-free.
struct JointFeedback {
    Header header;
    std::size_t joint_count{};
    FixedAxisArray position{}, velocity{}, effort{};
    FixedAxisArray motor_position{}, motor_velocity{}, motor_effort{};
    std::array<std::int64_t, kMaxMotors> sample_ns{};
};

struct InternalJointTarget {
    Header header;
    std::uint64_t target_sequence{};
    std::int64_t valid_until_ns{};
    std::uint32_t has_target{};
    std::uint32_t joint_count{};
    MotorMode mode{MotorMode::Controlling};
    AnkleSpace ankle_space{AnkleSpace::Joint};
    bool recovering{};  // Internal only. Never transmitted to the driver.
    FixedAxisArray position{}, velocity{}, effort{}, kp{}, kd{};
};

// Optional SDK application overrides can only narrow the driver's layout.
struct AnkleLimits {
    std::optional<double> pitch_limit;
    std::optional<double> roll_limit;
};

struct MotionConfig {
    static MotionConfig load(const std::string& path);
    void bind_model(RobotModel topology);
    std::string default_gains_error() const;

    std::size_t joint_count() const noexcept { return model.joint_count(); }

    bool public_endpoints{false};
    Transport transport{Transport::Shm};
    bool enable_process_lock{false};
    bool pin_control_thread{false};
    std::string urdf;
    bool self_collision_check{false};
    double reset_seconds{3.0};
    double reset_tolerance{0.12};
    AnkleLimits ankle_limits;
    std::vector<std::string> interfaces{"lo"};
    double control_hz{500.0};
    double feedback_timeout{0.2};
    double command_timeout{0.2};
    double enable_timeout{5.0};
    double parameter_timeout{8.0};

    RobotModel model;
    std::unordered_map<std::string, double> stand_by_joint;
    std::unordered_map<std::string, JointGain> gains_by_joint;
    LoadStandardJointConfig load_joint;
    JointVector stand_position;
    JointVector default_kp;
    JointVector default_kd;
    std::string default_gains_issue;
};

bool motor_feedback_fresh(const open_bridge::MotorState& state, std::int64_t now, double timeout);
std::string validate_target(const InternalJointTarget& target, const MotionConfig& config);
std::string validate_motor_output(const open_bridge::MotorControl& control, const MotionConfig& config);
using PositionWindows = std::array<PositionWindow, kMaxMotors>;
// Default to strict admission. A reset can collect soft excursions after validating every axis.
std::string validate_feedback_position(const JointFeedback& feedback, const MotionConfig& config,
                                       PositionWindows* windows = nullptr, std::int64_t control_start_ns = 0,
                                       bool* outside = nullptr);
std::string position_error(const JointFeedback& feedback, const MotionConfig& config,
                           std::size_t index, const char* cause);

}  // namespace open_bridge::sdk::internal

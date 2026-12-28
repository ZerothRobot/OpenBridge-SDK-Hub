#pragma once
#include "open_bridge/sdk.hpp"
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace open_bridge::comms::robot { class Node; }

// Internal product-only factory (excluded from installed user SDK headers).
// Allows open_bridge_robot to use same-host SHM transport through the exact same
// public sdk::Robot interface, without exposing Standard/SHM mode to user docs or APIs.
namespace open_bridge::sdk::internal {

// Call before creating a shared motion node, even if Robot is constructed later.
void prepare_motion_reception();

struct JointGain {
    double kp{};
    double kd{};
};

struct StandardJointConfig {
    std::optional<double> stand_position;
    std::optional<JointGain> gains;
};

using LoadStandardJointConfig = std::function<StandardJointConfig(const std::string&)>;

struct StandardControlConfig {
    double control_hz{500.0};
    double stand_duration_seconds{3.0};
    double stand_tolerance_rad{0.12};
    LoadStandardJointConfig load_joint;
};

struct StandardOptions {
    std::string topic_namespace;
    std::string config;
    std::vector<std::string> interfaces;  // Empty uses config [dds].interfaces.
    bool enable_process_lock{true};
    bool pin_control_thread{true};
    std::optional<StandardControlConfig> control;
    std::string urdf;
    bool self_collision_check{false};
};

std::unique_ptr<Robot> make_standard_robot(
    const StandardOptions& options, std::shared_ptr<comms::robot::Node> node = {});

// Read current status and the original driver failure from the same safety snapshot.
DeviceStatus supervision_status(Robot& robot, std::string& driver_detail);

}  // namespace open_bridge::sdk::internal

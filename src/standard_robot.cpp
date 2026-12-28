#include "open_bridge/internal/standard_robot.hpp"
#include "detail/robot_bridge.hpp"
#include <cmath>
#include <stdexcept>

namespace open_bridge::sdk::internal {

std::unique_ptr<Robot> make_standard_robot(
    const StandardOptions& options, std::shared_ptr<comms::robot::Node> node) {
    MotionConfig config;
    if (options.control) {
        if (!std::isfinite(options.control->control_hz) || options.control->control_hz <= 0.0 ||
            !std::isfinite(options.control->stand_duration_seconds) ||
            options.control->stand_duration_seconds <= 0.0 ||
            !std::isfinite(options.control->stand_tolerance_rad) ||
            options.control->stand_tolerance_rad <= 0.0) {
            throw std::invalid_argument("StandardControlConfig values must be finite and positive");
        }
        config.control_hz = options.control->control_hz;
        config.reset_seconds = options.control->stand_duration_seconds;
        config.reset_tolerance = options.control->stand_tolerance_rad;
        config.load_joint = options.control->load_joint;
    } else {
        if (options.config.empty()) {
            throw std::invalid_argument("StandardOptions requires startup configuration");
        }
        config = MotionConfig::load(options.config);
    }
    if (!options.urdf.empty()) config.urdf = options.urdf;
    if (options.self_collision_check) config.self_collision_check = true;
    if (config.self_collision_check && config.urdf.empty())
        throw std::invalid_argument("self_collision_check requires a URDF");
    config.public_endpoints = true;
    config.transport = Transport::Shm;
    config.enable_process_lock = options.enable_process_lock;
    config.pin_control_thread = options.pin_control_thread;
    if (!options.interfaces.empty()) config.interfaces = options.interfaces;
    if (config.pin_control_thread) prepare_motion_reception();
    if (!node) {
        node = std::make_shared<comms::robot::Node>(
            comms::robot::InitStandard({options.topic_namespace, true, config.interfaces}));
    }
    return RobotBridge::create(config, std::move(node));
}

DeviceStatus supervision_status(Robot& robot, std::string& driver_detail) {
    return RobotBridge::impl(robot)->runtime.motion().device_status(&driver_detail);
}

}  // namespace open_bridge::sdk::internal

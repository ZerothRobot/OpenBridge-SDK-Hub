#include "detail/robot_bridge.hpp"
#include <stdexcept>

namespace open_bridge::sdk {

Robot::Robot(const Options& options) {
    if (options.config.empty()) {
        throw std::invalid_argument("Robot requires Options.config (host TOML file)");
    }
    auto config = internal::MotionConfig::load(options.config);
    config.public_endpoints = true;
    config.transport = options.mode == Mode::RemoteDevelopment
                           ? internal::Transport::DdsRemote : internal::Transport::Dds;
    config.enable_process_lock = options.enable_process_lock;
    config.pin_control_thread = options.mode == Mode::Development;
    if (!options.interfaces.empty()) config.interfaces = options.interfaces;
    if (config.pin_control_thread) internal::prepare_motion_reception();
    auto node = std::make_shared<comms::robot::Node>(
        comms::robot::Init({options.topic_namespace, true, config.interfaces}));
    impl_ = std::make_shared<Impl>(config, std::move(node));
}

}  // namespace open_bridge::sdk

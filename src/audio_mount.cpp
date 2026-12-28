#include "open_bridge/audio.hpp"

#include "detail/audio_impl.hpp"
#include "detail/robot_bridge.hpp"
#include <stdexcept>

namespace open_bridge::sdk {

Audio::Audio(Robot& robot) : Audio(robot, AudioOptions{}.rpc_timeout) {}

Audio::Audio(Robot& robot, std::chrono::milliseconds rpc_timeout) {
    const auto owner = internal::RobotBridge::impl(robot);
    // Only the SDK's development modes support mounting audio on a Robot.
    if (owner->config.transport == internal::Transport::Shm) {
        throw std::invalid_argument("the process node does not declare audio endpoints");
    }
    impl_ = Impl::create(owner->node, rpc_timeout,
                         &internal::RobotBridge::assert_outside_model_callback);
}

}  // namespace open_bridge::sdk

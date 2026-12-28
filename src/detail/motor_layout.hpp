#pragma once
#include "detail/motion_config.hpp"
#include "open_bridge_comms/detail/robot_endpoints.hpp"
#include <atomic>
#include <mutex>

namespace open_bridge::sdk::internal {

RobotModel decode_motor_layout(const comms::MotorLayoutResponse& response,
                               const AnkleLimits& limits = {});

class MotorLayoutClient {
public:
    explicit MotorLayoutClient(const comms::detail::RobotIo& node, AnkleLimits limits = {});

    RobotModel initial_model() const;
    MotorLayout query();
    void verify_driver(std::uint64_t boot_id);
    bool matches(std::uint64_t boot_id) const noexcept {
        return boot_id == verified_boot_.load(std::memory_order_relaxed);
    }

private:
    comms::MotorLayoutResponse request();

    comms::ServiceClient<comms::DDSServiceGetMotorLayout> client_;
    const AnkleLimits limits_;
    std::mutex mutex_;
    const comms::MotorLayoutResponse initial_;
    std::atomic<std::uint64_t> verified_boot_;
};

}  // namespace open_bridge::sdk::internal

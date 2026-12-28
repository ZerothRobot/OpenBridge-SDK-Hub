#pragma once
#include "detail/motion_config.hpp"
#include "open_bridge_comms/detail/robot_endpoints.hpp"
#include <functional>
#include <memory>

namespace open_bridge::sdk::internal {

struct SensorHandlers {
    std::function<void(const open_bridge::ImuState&)> imu;
    std::function<void(const comms::MotorSamples&)> shm_motor;
    std::function<void(const comms::JointState&)> dds_motor;
};

class MotionTransport {
public:
    virtual ~MotionTransport() = default;
    virtual bool write(const open_bridge::MotorControl& control, std::uint64_t activation_id) = 0;
    virtual void close() = 0;
};

std::unique_ptr<MotionTransport> make_transport(
    const comms::detail::RobotIo& node, Transport mode, SensorHandlers handlers);

}  // namespace open_bridge::sdk::internal

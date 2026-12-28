#pragma once
#include "detail/motion_config.hpp"
#include "open_bridge/kinematics.hpp"
#include <array>
#include <vector>

namespace open_bridge::sdk::internal {

using AnkleJacobians = std::array<AnkleJacobian, kMaxMotors / 2>;

class JointMapping {
public:
    explicit JointMapping(const MotionConfig& config);

    std::size_t joint_count() const noexcept { return config_.joint_count(); }
    const MotionConfig& config() const noexcept { return config_; }
    std::size_t ankle_count() const noexcept { return ankles_.size(); }

    void feedback(const open_bridge::MotorState& raw, JointFeedback& joints,
                  AnkleJacobians& out_jacobians) const;
    open_bridge::MotorControl command(const InternalJointTarget& target,
                                      const JointFeedback& joints,
                                      const AnkleJacobians& jacobians) const;

private:
    MotionConfig config_;
    std::vector<ParallelAnkle> ankles_;
};

}  // namespace open_bridge::sdk::internal

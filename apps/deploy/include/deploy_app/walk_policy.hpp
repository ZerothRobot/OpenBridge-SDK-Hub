#pragma once
#include "open_bridge/model.hpp"
#include <array>
#include <cstddef>
#include <mutex>
#include <vector>

namespace open_bridge::deploy_app {

// Pure Walk observation and action adapter. ONNX execution and robot lifecycle stay outside.
class WalkPolicy {
public:
    static constexpr std::size_t kActionDim = 21;

    WalkPolicy(std::size_t active_joint_count,
               std::vector<std::size_t> model_to_active,
               open_bridge::sdk::JointVector model_default_position,
               open_bridge::sdk::JointVector active_stand_position);

    void set_velocity(double forward, double lateral, double yaw_rate);
    void reset(std::vector<float>& output);
    void set_input(const std::array<double, 4>& orientation,
                   const std::array<double, 3>& angular_velocity,
                   const open_bridge::sdk::JointVector& position,
                   const open_bridge::sdk::JointVector& velocity,
                   std::vector<float>& input,
                   const std::vector<float>& previous_output,
                   bool first_step);
    open_bridge::sdk::JointVector target(std::vector<float>& output) const;

private:
    std::size_t active_joint_count_{};
    std::vector<std::size_t> model_to_active_;
    open_bridge::sdk::JointVector model_default_position_;
    open_bridge::sdk::JointVector active_stand_position_;
    open_bridge::sdk::ObservationHistory<10> history_{72};
    mutable std::mutex mutex_;
    std::array<double, 3> velocity_{};
};

}  // namespace open_bridge::deploy_app

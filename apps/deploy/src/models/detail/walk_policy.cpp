#include "deploy_app/walk_policy.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace open_bridge::deploy_app {

WalkPolicy::WalkPolicy(std::size_t active_joint_count,
                       std::vector<std::size_t> model_to_active,
                       open_bridge::sdk::JointVector model_default_position,
                       open_bridge::sdk::JointVector active_stand_position)
    : active_joint_count_(active_joint_count),
      model_to_active_(std::move(model_to_active)),
      model_default_position_(std::move(model_default_position)),
      active_stand_position_(std::move(active_stand_position)) {
    if (model_to_active_.size() != kActionDim || model_default_position_.size() != kActionDim) {
        throw std::invalid_argument("WalkPolicy requires 21 model joints and default positions");
    }
    if (active_stand_position_.size() != active_joint_count_) {
        throw std::invalid_argument("WalkPolicy stand position size mismatch");
    }
    for (std::size_t idx : model_to_active_) {
        if (idx >= active_joint_count_) {
            throw std::out_of_range("WalkPolicy joint index out of active range");
        }
    }
    for (double value : model_default_position_) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("non-finite Walk default position");
        }
    }
}

void WalkPolicy::set_velocity(double forward, double lateral, double yaw_rate) {
    for (double value : {forward, lateral, yaw_rate}) {
        if (!std::isfinite(value)) {
            throw std::invalid_argument("walk velocity must be finite");
        }
    }
    std::lock_guard<std::mutex> lock(mutex_);
    velocity_ = {forward, lateral, yaw_rate};
}

void WalkPolicy::reset(std::vector<float>& output) {
    history_.reset();
    std::fill(output.begin(), output.end(), 0.0f);
}

void WalkPolicy::set_input(const std::array<double, 4>& orientation,
                           const std::array<double, 3>& angular_velocity,
                           const open_bridge::sdk::JointVector& position,
                           const open_bridge::sdk::JointVector& velocity,
                           std::vector<float>& input,
                           const std::vector<float>& previous_output,
                           bool first_step) {
    if (input.size() != 720 || previous_output.size() != kActionDim) {
        throw std::logic_error("walk buffers must be 720 input and 21 output values");
    }
    if (position.size() != active_joint_count_ || velocity.size() != active_joint_count_) {
        throw std::logic_error("walk feedback size does not match active joint count");
    }
    const auto gravity = open_bridge::sdk::projected_gravity(orientation);
    if (gravity[2] > (first_step ? -0.8 : -0.5)) {
        throw std::runtime_error("walk posture threshold exceeded");
    }
    std::array<double, 3> command;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        command = velocity_;
    }

    std::array<float, 72> frame{};
    for (std::size_t i = 0; i < 3; ++i) {
        frame[i] = static_cast<float>(angular_velocity[i]);
        frame[3 + i] = static_cast<float>(gravity[i]);
        frame[6 + i] = static_cast<float>(std::abs(command[i]) < 0.1 ? 0.0 : command[i]);
    }
    for (std::size_t i = 0; i < kActionDim; ++i) {
        const auto active = model_to_active_[i];
        frame[9 + i] = static_cast<float>(position[active] - model_default_position_[i]);
        frame[30 + i] = static_cast<float>(velocity[active]);
        frame[51 + i] = previous_output[i];
    }
    for (float& value : frame) {
        if (!std::isfinite(value)) {
            throw std::runtime_error("non-finite walk observation");
        }
        value = std::clamp(value, -100.0f, 100.0f);
    }
    history_.push(frame);
    std::copy(history_.values().begin(), history_.values().end(), input.begin());
}

open_bridge::sdk::JointVector WalkPolicy::target(std::vector<float>& output) const {
    if (output.size() != kActionDim) {
        throw std::logic_error("walk output must contain 21 values");
    }
    auto result = active_stand_position_;
    for (std::size_t i = 0; i < kActionDim; ++i) {
        if (!std::isfinite(output[i])) {
            throw std::runtime_error("non-finite walk action");
        }
        output[i] = std::clamp(output[i], -100.0f, 100.0f);
        result[model_to_active_[i]] =
            model_default_position_[i] + 0.25 * static_cast<double>(output[i]);
    }
    return result;
}

}  // namespace open_bridge::deploy_app

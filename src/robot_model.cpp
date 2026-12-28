#include "open_bridge/robot_model.hpp"
#include <stdexcept>
#include <utility>

namespace open_bridge::sdk {

AnkleGeometry AnkleGeometry::left_default() { return AnkleGeometry{}; }

AnkleGeometry AnkleGeometry::right_default() {
    AnkleGeometry g;
    std::swap(g.zl, g.zr);
    std::swap(g.hl, g.hr);
    return g;
}

RobotModel::RobotModel(std::vector<JointSpec> joints, std::vector<AnkleSpec> ankles)
    : joints_(std::move(joints)),
      ankles_(std::move(ankles)),
      ankle_coupled_(joints_.size(), false) {
    name_to_index_.reserve(joints_.size());
    for (std::size_t i = 0; i < joints_.size(); ++i) {
        joints_[i].index = i;
        if (joints_[i].name.empty()) {
            throw std::invalid_argument("joint name must not be empty");
        }
        if (!name_to_index_.emplace(joints_[i].name, i).second) {
            throw std::invalid_argument("duplicate active joint name: " + joints_[i].name);
        }
    }
    for (const auto& ankle : ankles_) {
        if (ankle.pitch_index >= joints_.size() || ankle.roll_index >= joints_.size() ||
            ankle.left_motor_index >= joints_.size() || ankle.right_motor_index >= joints_.size()) {
            throw std::out_of_range("ankle joint index out of range: " + ankle.name);
        }
        ankle_coupled_[ankle.pitch_index] = true;
        ankle_coupled_[ankle.roll_index] = true;
        ankle_coupled_[ankle.left_motor_index] = true;
        ankle_coupled_[ankle.right_motor_index] = true;
    }
}

const JointSpec& RobotModel::joint(std::size_t index) const {
    if (index >= joints_.size()) {
        throw std::out_of_range("joint index out of range: " + std::to_string(index));
    }
    return joints_[index];
}

const JointSpec& RobotModel::joint(const std::string& name) const {
    const auto idx = find_joint(name);
    if (!idx) throw std::out_of_range("unknown or inactive joint: " + name);
    return joints_[*idx];
}

std::vector<std::string> RobotModel::joint_names() const {
    std::vector<std::string> names;
    names.reserve(joints_.size());
    for (const auto& j : joints_) names.push_back(j.name);
    return names;
}

bool RobotModel::has_joint(const std::string& name) const noexcept {
    return name_to_index_.find(name) != name_to_index_.end();
}

std::optional<std::size_t> RobotModel::find_joint(const std::string& name) const noexcept {
    const auto it = name_to_index_.find(name);
    if (it == name_to_index_.end()) return std::nullopt;
    return it->second;
}

bool RobotModel::is_ankle_coupled(std::size_t index) const noexcept {
    return index < ankle_coupled_.size() && ankle_coupled_[index];
}

}  // namespace open_bridge::sdk

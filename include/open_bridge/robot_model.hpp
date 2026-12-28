#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace open_bridge::sdk {

inline constexpr std::size_t kMaxMotors = 24;
using JointVector = std::vector<double>;

struct JointSpec {
    std::size_t index{};         // Active joint slot in [0, joint_count()).
    std::string name;            // Unique logical joint name.
    double sign{1.0};            // +1.0 or -1.0 (motor -> joint direction).
    double torque_limit{};       // Nm.
    double max_kp{70.0};
    double max_kd{5.0};
    double lower_position{};     // Physical joint soft feedback limit (rad).
    double upper_position{};
    double velocity_limit{12.0}; // rad/s.
};

struct AnkleGeometry {
    double l{26.0};
    double lm{30.05};
    double hl{89.451};
    double hr{148.271};
    double z0{0.0};
    double d{22.0};
    double df{14.0};
    double zl{89.0};
    double zr{148.0};

    static AnkleGeometry left_default();
    static AnkleGeometry right_default();
};

struct AnkleSpec {
    std::string name;
    std::string side;  // "left" or "right".
    std::size_t pitch_index{};
    std::size_t roll_index{};
    std::size_t left_motor_index{};
    std::size_t right_motor_index{};
    AnkleGeometry geometry;
};

class RobotModel {
public:
    RobotModel() = default;
    RobotModel(std::vector<JointSpec> joints, std::vector<AnkleSpec> ankles);

    std::size_t joint_count() const noexcept { return joints_.size(); }
    const std::vector<JointSpec>& joints() const noexcept { return joints_; }
    const JointSpec& joint(std::size_t index) const;
    const JointSpec& joint(const std::string& name) const;
    std::vector<std::string> joint_names() const;

    bool has_joint(const std::string& name) const noexcept;
    std::optional<std::size_t> find_joint(const std::string& name) const noexcept;

    const std::vector<AnkleSpec>& ankles() const noexcept { return ankles_; }
    bool is_ankle_coupled(std::size_t index) const noexcept;

private:
    std::vector<JointSpec> joints_;
    std::vector<AnkleSpec> ankles_;
    std::unordered_map<std::string, std::size_t> name_to_index_;
    std::vector<bool> ankle_coupled_;
};

struct MotorLayout {
    std::uint64_t boot_id{};
    RobotModel model;
};

}  // namespace open_bridge::sdk

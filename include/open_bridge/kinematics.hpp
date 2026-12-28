#pragma once
#include "open_bridge/robot_model.hpp"
#include <array>
#include <memory>

namespace open_bridge::sdk {

// Offline URDF forward kinematics. Link poses are relative to the root link.
// No Robot, transport, model weights or mesh files are required.
class Kinematics {
public:
    struct Pose {
        std::array<double, 3> position;     // metres
        std::array<double, 4> orientation;  // quaternion w,x,y,z
    };
    static Kinematics from_urdf_file(const std::string& path);
    static Kinematics from_urdf(const std::string& xml);
    Kinematics(Kinematics&&) noexcept;
    Kinematics& operator=(Kinematics&&) noexcept;
    ~Kinematics();

    // Before bind(), update accepts non-fixed joints in XML declaration order.
    // After bind(), pass Robot::feedback().joints.position (joint-space ankles).
    void bind(const RobotModel& model);
    void update(const JointVector& position);
    Pose pose(const std::string& link) const;
    double distance(const std::string& first, const std::string& second) const;

private:
    struct Impl;
    explicit Kinematics(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

struct AnkleJointState {
    double pitch{};
    double roll{};
};

struct AnkleMotorState {
    double left_motor{};
    double right_motor{};
};

struct AnkleJacobian {
    // Columns: [roll, pitch], Rows: [left_motor, right_motor].
    std::array<std::array<double, 2>, 2> m{{{1.0, 0.0}, {0.0, 1.0}}};

    double determinant() const noexcept {
        return m[0][0] * m[1][1] - m[0][1] * m[1][0];
    }
};

struct AnkleCommandInput {
    AnkleJointState target_pos{};
    AnkleJointState target_vel{};
    AnkleJointState target_effort{};
    AnkleJointState kp{};
    AnkleJointState kd{};
};

struct AnkleMotorMitCommand {
    double left_effort{};
    double left_kd{};
    double right_effort{};
    double right_kd{};
};

// Public parallel-ankle kinematics and dynamics helper (zero Eigen header exposure).
class ParallelAnkle {
public:
    explicit ParallelAnkle(AnkleGeometry geometry);

    const AnkleGeometry& geometry() const noexcept { return geometry_; }

    AnkleMotorState ik(AnkleJointState joint) const;
    AnkleJointState fk(AnkleMotorState motor,
                       AnkleJointState initial_guess = {},
                       int max_iter = 50,
                       double tol = 1e-4) const;
    AnkleJacobian jacobian(AnkleJointState joint, double dt = 1e-6) const;

    AnkleJointState joint_velocity(AnkleMotorState motor_vel, const AnkleJacobian& j) const;
    AnkleJointState joint_effort(AnkleMotorState motor_effort, const AnkleJacobian& j) const;

    AnkleMotorMitCommand motor_command(const AnkleCommandInput& cmd,
                                       AnkleJointState current_pos,
                                       AnkleMotorState current_motor_vel,
                                       const AnkleJacobian& j,
                                       double left_torque_limit,
                                       double left_max_kd,
                                       double right_torque_limit,
                                       double right_max_kd) const;

private:
    AnkleGeometry geometry_;
};

}  // namespace open_bridge::sdk

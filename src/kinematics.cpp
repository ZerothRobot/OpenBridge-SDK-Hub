#include "open_bridge/kinematics.hpp"
#include <Eigen/Dense>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace open_bridge::sdk {
namespace {

inline constexpr double kPi = 3.14159265358979323846;

Eigen::Matrix2d to_eigen(const AnkleJacobian& j) {
    Eigen::Matrix2d out;
    out << j.m[0][0], j.m[0][1],
           j.m[1][0], j.m[1][1];
    return out;
}

}  // namespace

ParallelAnkle::ParallelAnkle(AnkleGeometry geometry) : geometry_(geometry) {}

AnkleMotorState ParallelAnkle::ik(AnkleJointState joint) const {
    if (!std::isfinite(joint.pitch) || !std::isfinite(joint.roll)) {
        throw std::invalid_argument("non-finite ankle joint state");
    }
    const auto& g = geometry_;
    const double tx_rad = joint.roll;
    const double ty_rad = joint.pitch;
    const double cx = std::cos(tx_rad);
    const double cy = std::cos(ty_rad);
    const double sx = std::sin(tx_rad);
    const double sy = std::sin(ty_rad);
    constexpr double eps = 1e-12;

    const double coff_AL = -2.0 * g.d * (g.df * cx - g.z0 * sx);
    const double coff_BL = 2.0 * g.d * (g.zl + g.l * sy - g.df * sx * cy - g.z0 * cx * cy);
    const double coff_CL =
        g.d * g.d + std::pow(g.lm - g.l * cy - g.df * sx * sy - g.z0 * cx * sy, 2.0) +
        std::pow(g.df * cx - g.z0 * sx, 2.0) +
        std::pow(g.zl + g.l * sy - g.df * sx * cy - g.z0 * cx * cy, 2.0);
    const double coff_DL = g.hl * g.hl - coff_CL;
    const double coff_RL = std::hypot(coff_AL, coff_BL);

    const double coff_AR = -2.0 * g.d * (g.df * cx + g.z0 * sx);
    const double coff_BR = -2.0 * g.d * (g.zr + g.l * sy + g.df * sx * cy - g.z0 * cx * cy);
    const double coff_CR =
        g.d * g.d + std::pow(g.lm - g.l * cy + g.df * sx * sy - g.z0 * cx * sy, 2.0) +
        std::pow(g.df * cx + g.z0 * sx, 2.0) +
        std::pow(g.zr + g.l * sy + g.df * sx * cy - g.z0 * cx * cy, 2.0);
    const double coff_DR = g.hr * g.hr - coff_CR;
    const double coff_RR = std::hypot(coff_AR, coff_BR);

    if (!std::isfinite(coff_RL) || !std::isfinite(coff_RR) || !std::isfinite(coff_DL) ||
        !std::isfinite(coff_DR) || coff_RL <= eps || coff_RR <= eps ||
        std::abs(coff_DL) > coff_RL + eps || std::abs(coff_DR) > coff_RR + eps) {
        throw std::runtime_error("unreachable ankle pose");
    }

    const double s_l = std::clamp(coff_DL / coff_RL, -1.0, 1.0);
    const double tML_rad = std::asin(s_l) - std::atan2(coff_AL, coff_BL);

    const double s_r = std::clamp(coff_DR / coff_RR, -1.0, 1.0);
    const double tMR_rad = kPi - std::asin(s_r) - std::atan2(coff_AR, coff_BR) - 2.0 * kPi;

    if (!std::isfinite(tML_rad) || !std::isfinite(tMR_rad)) {
        throw std::runtime_error("non-finite ankle IK result");
    }
    return {tML_rad, tMR_rad};
}

AnkleJointState ParallelAnkle::fk(AnkleMotorState motor, AnkleJointState initial_guess,
                                  int max_iter, double tol) const {
    if (!std::isfinite(motor.left_motor) || !std::isfinite(motor.right_motor) ||
        !std::isfinite(initial_guess.pitch) || !std::isfinite(initial_guess.roll)) {
        throw std::invalid_argument("non-finite ankle FK input");
    }
    double tx = initial_guess.roll;
    double ty = initial_guess.pitch;
    constexpr double dt = 1e-6;
    constexpr double max_step = 0.1;

    for (int iter = 0; iter < max_iter; ++iter) {
        const auto calc = ik({ty, tx});
        const double e_tML = calc.left_motor - motor.left_motor;
        const double e_tMR = calc.right_motor - motor.right_motor;
        if (std::hypot(e_tML, e_tMR) < tol) break;

        const auto calc_tx = ik({ty, tx + dt});
        const double df1_dtx = (calc_tx.left_motor - calc.left_motor) / dt;
        const double df2_dtx = (calc_tx.right_motor - calc.right_motor) / dt;

        const auto calc_ty = ik({ty + dt, tx});
        const double df1_dty = (calc_ty.left_motor - calc.left_motor) / dt;
        const double df2_dty = (calc_ty.right_motor - calc.right_motor) / dt;

        const double det = df1_dtx * df2_dty - df1_dty * df2_dtx;
        double delta_tx{}, delta_ty{};
        if (std::abs(det) < 1e-10) {
            constexpr double alpha = 0.01;
            delta_tx = -alpha * (e_tML * df1_dtx + e_tMR * df2_dtx);
            delta_ty = -alpha * (e_tML * df1_dty + e_tMR * df2_dty);
        } else {
            delta_tx = -(df2_dty * e_tML - df1_dty * e_tMR) / det;
            delta_ty = -(-df2_dtx * e_tML + df1_dtx * e_tMR) / det;
        }

        const double step_norm = std::hypot(delta_tx, delta_ty);
        if (step_norm > max_step) {
            delta_tx *= max_step / step_norm;
            delta_ty *= max_step / step_norm;
        }
        tx += delta_tx;
        ty += delta_ty;
    }

    const auto verify = ik({ty, tx});
    if (!std::isfinite(tx) || !std::isfinite(ty) ||
        std::hypot(verify.left_motor - motor.left_motor, verify.right_motor - motor.right_motor) >
            tol) {
        throw std::runtime_error("ankle FK did not converge");
    }
    return {ty, tx};
}

AnkleJacobian ParallelAnkle::jacobian(AnkleJointState joint, double dt) const {
    const auto base = ik(joint);
    const auto d_roll = ik({joint.pitch, joint.roll + dt});
    const auto d_pitch = ik({joint.pitch + dt, joint.roll});

    AnkleJacobian j;
    j.m[0][0] = (d_roll.left_motor - base.left_motor) / dt;
    j.m[0][1] = (d_pitch.left_motor - base.left_motor) / dt;
    j.m[1][0] = (d_roll.right_motor - base.right_motor) / dt;
    j.m[1][1] = (d_pitch.right_motor - base.right_motor) / dt;
    return j;
}

AnkleJointState ParallelAnkle::joint_velocity(AnkleMotorState motor_vel,
                                              const AnkleJacobian& j) const {
    const Eigen::Matrix2d J = to_eigen(j);
    if (!J.allFinite() || std::abs(J.determinant()) < 1e-5) {
        throw std::runtime_error("singular ankle Jacobian");
    }
    const Eigen::Vector2d v = J.inverse() * Eigen::Vector2d(motor_vel.left_motor, motor_vel.right_motor);
    return {v[1], v[0]};
}

AnkleJointState ParallelAnkle::joint_effort(AnkleMotorState motor_effort,
                                            const AnkleJacobian& j) const {
    const Eigen::Matrix2d J = to_eigen(j);
    if (!J.allFinite()) {
        throw std::runtime_error("non-finite ankle Jacobian");
    }
    const Eigen::Vector2d t =
        J.transpose() * Eigen::Vector2d(motor_effort.left_motor, motor_effort.right_motor);
    return {t[1], t[0]};
}

AnkleMotorMitCommand ParallelAnkle::motor_command(
    const AnkleCommandInput& cmd, AnkleJointState current_pos, AnkleMotorState current_motor_vel,
    const AnkleJacobian& j, double left_torque_limit, double left_max_kd,
    double right_torque_limit, double right_max_kd) const {
    const Eigen::Matrix2d J = to_eigen(j);
    if (!J.allFinite() || std::abs(J.determinant()) < 1e-5) {
        throw std::runtime_error("singular ankle Jacobian");
    }
    const Eigen::Matrix2d inv = J.inverse();
    const Eigen::Vector2d stiffness(
        cmd.kp.roll * (cmd.target_pos.roll - current_pos.roll) + cmd.target_effort.roll +
            cmd.kd.roll * cmd.target_vel.roll,
        cmd.kp.pitch * (cmd.target_pos.pitch - current_pos.pitch) + cmd.target_effort.pitch +
            cmd.kd.pitch * cmd.target_vel.pitch);
    const Eigen::Matrix2d damping =
        inv.transpose() * Eigen::Vector2d(cmd.kd.roll, cmd.kd.pitch).asDiagonal() * inv;
    const Eigen::Vector2d feedforward = inv.transpose() * stiffness;
    const Eigen::Vector2d v(current_motor_vel.left_motor, current_motor_vel.right_motor);

    const std::array<double, 2> limits{left_torque_limit, right_torque_limit};
    const std::array<double, 2> max_kds{left_max_kd, right_max_kd};
    std::array<double, 2> out_kd{};
    std::array<double, 2> out_effort{};
    for (int k = 0; k < 2; ++k) {
        out_kd[k] = std::clamp(damping(k, k), 0.0, std::min(3.5, max_kds[k]));
        const double ff = feedforward[k] - damping(k, 1 - k) * v[1 - k] -
                          (damping(k, k) - out_kd[k]) * v[k];
        const double total = std::clamp(ff - out_kd[k] * v[k], -limits[k], limits[k]);
        out_effort[k] = std::clamp(total + out_kd[k] * v[k], -limits[k], limits[k]);
    }
    return {out_effort[0], out_kd[0], out_effort[1], out_kd[1]};
}

}  // namespace open_bridge::sdk

#include "detail/joint_mapping.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace open_bridge::sdk::internal {

JointMapping::JointMapping(const MotionConfig& config) : config_(config) {
    if (config_.model.ankles().size() > std::tuple_size_v<AnkleJacobians>) {
        throw std::invalid_argument("too many ankle pairs");
    }
    ankles_.reserve(config_.model.ankles().size());
    for (const auto& ankle : config_.model.ankles()) {
        ankles_.emplace_back(ankle.geometry);
    }
}

void JointMapping::feedback(const open_bridge::MotorState& raw, JointFeedback& s,
                            AnkleJacobians& out_jacobians) const {
    const std::size_t n = config_.joint_count();
    s.header = raw.header;
    s.joint_count = n;
    for (std::size_t i = 0; i < n; ++i) {
        const double sign = config_.model.joint(i).sign;
        s.motor_position[i] = raw.position[i] * sign;
        s.motor_velocity[i] = raw.velocity[i] * sign;
        s.motor_effort[i] = raw.effort[i] * sign;
        s.sample_ns[i] = raw.sample_ns[i];
        if (!config_.model.is_ankle_coupled(i)) {
            s.position[i] = s.motor_position[i];
            s.velocity[i] = s.motor_velocity[i];
            s.effort[i] = s.motor_effort[i];
        }
    }

    const auto& ankle_specs = config_.model.ankles();
    out_jacobians.fill(AnkleJacobian{});
    for (std::size_t a = 0; a < ankle_specs.size(); ++a) {
        const auto& spec = ankle_specs[a];
        const std::size_t pitch = spec.pitch_index;
        const std::size_t roll = spec.roll_index;
        const std::size_t ml = spec.left_motor_index;
        const std::size_t mr = spec.right_motor_index;
        if (!s.sample_ns[ml] || !s.sample_ns[mr]) continue;

        const auto& solver = ankles_[a];
        const AnkleJointState pos =
            solver.fk({s.motor_position[ml], s.motor_position[mr]},
                      {s.position[pitch], s.position[roll]}, 50, kAnkleFkTolerance);
        const AnkleJacobian j = solver.jacobian(pos);
        if (!std::isfinite(j.determinant()) || std::abs(j.determinant()) < 1e-5) {
            throw std::runtime_error("singular ankle Jacobian (" + spec.name + ")");
        }
        const AnkleJointState vel =
            solver.joint_velocity({s.motor_velocity[ml], s.motor_velocity[mr]}, j);
        const AnkleJointState eff =
            solver.joint_effort({s.motor_effort[ml], s.motor_effort[mr]}, j);

        out_jacobians[a] = j;
        s.position[pitch] = pos.pitch;
        s.position[roll] = pos.roll;
        s.velocity[pitch] = vel.pitch;
        s.velocity[roll] = vel.roll;
        s.effort[pitch] = eff.pitch;
        s.effort[roll] = eff.roll;
    }
}

open_bridge::MotorControl JointMapping::command(
    const InternalJointTarget& t, const JointFeedback& s,
    const AnkleJacobians& jacobians) const {
    const std::size_t n = config_.joint_count();
    struct AxisCmd { double position{}, velocity{}, effort{}, kp{}, kd{}; };
    std::array<AxisCmd, kMaxMotors> output{};
    const bool motors = t.ankle_space == AnkleSpace::Motor;
    const auto& position = motors ? s.motor_position : s.position;
    const auto& velocity = motors ? s.motor_velocity : s.velocity;
    const double torque_scale = t.recovering ? 0.1 : 1.0;

    for (std::size_t i = 0; i < n; ++i) {
        const auto& spec = config_.model.joint(i);
        const double damping = t.kd[i] * (t.velocity[i] - velocity[i]);
        const double desired = t.kp[i] * (t.position[i] - position[i]) + damping + t.effort[i];
        const double limit = spec.torque_limit * torque_scale;
        const double limited = std::clamp(desired, -limit, limit);
        auto& o = output[i];
        o.kp = t.kp[i];
        o.kd = t.kd[i];
        o.velocity = t.velocity[i] * spec.sign;
        o.position =
            (t.kp[i] > 1e-9 ? position[i] + (limited - damping - t.effort[i]) / t.kp[i]
                            : t.position[i]) *
            spec.sign;
        o.effort = (t.kp[i] > 1e-9 ? t.effort[i] : limited - damping) * spec.sign;
    }

    const auto& ankle_specs = config_.model.ankles();
    for (std::size_t a = 0; !motors && a < ankle_specs.size(); ++a) {
        const auto& spec = ankle_specs[a];
        const std::size_t pitch = spec.pitch_index;
        const std::size_t roll = spec.roll_index;
        const std::size_t ml = spec.left_motor_index;
        const std::size_t mr = spec.right_motor_index;
        const auto& left_spec = config_.model.joint(ml);
        const auto& right_spec = config_.model.joint(mr);
        const auto damping_limit = [&](const JointSpec& motor, double velocity) {
            if (!t.recovering || velocity == 0.0) return motor.max_kd;
            return std::min(motor.max_kd, motor.torque_limit * torque_scale / std::abs(velocity));
        };

        AnkleCommandInput input{
            {t.position[pitch], t.position[roll]},
            {t.velocity[pitch], t.velocity[roll]},
            {t.effort[pitch], t.effort[roll]},
            {t.kp[pitch], t.kp[roll]},
            {t.kd[pitch], t.kd[roll]},
        };
        // Only coupled ankles have a joint boundary distinct from the driver's
        // shaft bounds. Taper pitch and roll separately before projecting both
        // together. Keep the measured-velocity damping term in motor_command.
        const auto taper = [&](std::size_t i, double& kp, double& speed, double& effort) {
            const auto& joint = config_.model.joint(i);
            const double drive = kp * (t.position[i] - s.position[i]) + t.kd[i] * speed + effort;
            if (drive == 0) return;
            const double gap = drive > 0 ? joint.upper_position - s.position[i]
                                         : s.position[i] - joint.lower_position;
            const double outward = std::max(0.0, drive > 0 ? s.velocity[i] : -s.velocity[i]);
            constexpr double degree = 3.14159265358979323846 / 180.0;
            const double width = std::min((joint.upper_position - joint.lower_position) * 0.5,
                                          degree + outward / config_.control_hz);
            if (gap >= width) return;
            const double fraction = std::max(0.0, gap / width);
            const double scale = fraction * fraction * (3.0 - 2.0 * fraction);
            kp *= scale;
            speed *= scale;
            effort *= scale;
        };
        taper(pitch, input.kp.pitch, input.target_vel.pitch, input.target_effort.pitch);
        taper(roll, input.kp.roll, input.target_vel.roll, input.target_effort.roll);
        const auto mit = ankles_[a].motor_command(
            input, {s.position[pitch], s.position[roll]},
            {s.motor_velocity[ml], s.motor_velocity[mr]}, jacobians[a],
            left_spec.torque_limit * torque_scale, damping_limit(left_spec, s.motor_velocity[ml]),
            right_spec.torque_limit * torque_scale, damping_limit(right_spec, s.motor_velocity[mr]));

        output[ml] = {s.motor_position[ml] * left_spec.sign, 0.0,
                      mit.left_effort * left_spec.sign, 0.0, mit.left_kd};
        output[mr] = {s.motor_position[mr] * right_spec.sign, 0.0,
                      mit.right_effort * right_spec.sign, 0.0, mit.right_kd};
    }

    open_bridge::MotorControl raw{};
    raw.has_target = 1;
    raw.mode = to_wire(t.mode);
    raw.motor_count = static_cast<std::uint32_t>(n);
    for (std::size_t i = 0; i < n; ++i) {
        raw.position[i] = output[i].position;
        raw.velocity[i] = output[i].velocity;
        raw.effort[i] = output[i].effort;
        raw.kp[i] = output[i].kp;
        raw.kd[i] = output[i].kd;
    }
    if (const auto err = validate_motor_output(raw, config_); !err.empty()) {
        throw std::runtime_error(err);
    }
    return raw;
}

}  // namespace open_bridge::sdk::internal

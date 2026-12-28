#include "detail/motion_config.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iomanip>
#include <limits>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <toml/toml.hpp>

namespace open_bridge::sdk::internal {
namespace {

// Built-in default PD gains for standard Mini3 joints.
// External [gains] entries in the application TOML override these values per joint.
struct BuiltinJointGain {
    const char* name;
    double kp;
    double kd;
};

constexpr BuiltinJointGain kBuiltinDefaultGains[] = {
    {"left_hip_pitch_joint",       60.0, 4.5},
    {"left_hip_roll_joint",        45.0, 4.0},
    {"left_hip_yaw_joint",         45.0, 4.0},
    {"left_knee_pitch_joint",      60.0, 4.5},
    {"left_ankle_pitch_joint",     50.0, 1.2},
    {"left_ankle_roll_joint",      45.0, 1.2},
    {"right_hip_pitch_joint",      60.0, 4.5},
    {"right_hip_roll_joint",       45.0, 4.0},
    {"right_hip_yaw_joint",        45.0, 4.0},
    {"right_knee_pitch_joint",     60.0, 4.5},
    {"right_ankle_pitch_joint",    50.0, 1.2},
    {"right_ankle_roll_joint",     45.0, 1.2},
    {"left_shoulder_pitch_joint",  30.0, 2.0},
    {"left_shoulder_roll_joint",   30.0, 2.0},
    {"left_shoulder_yaw_joint",    30.0, 2.0},
    {"left_elbow_pitch_joint",     30.0, 2.0},
    {"waist_yaw_joint",            45.0, 4.0},
    {"right_shoulder_pitch_joint", 30.0, 2.0},
    {"right_shoulder_roll_joint",  30.0, 2.0},
    {"right_shoulder_yaw_joint",   30.0, 2.0},
    {"right_elbow_pitch_joint",    30.0, 2.0},
};

std::optional<JointGain> builtin_default_gain(const std::string& name) {
    for (const auto& entry : kBuiltinDefaultGains) {
        if (name == entry.name) return JointGain{entry.kp, entry.kd};
    }
    return std::nullopt;
}

void reject_unknown(const toml::value& value, const std::set<std::string>& allowed,
                    const std::string& section) {
    if (!value.is_table()) throw std::runtime_error(section + " must be a TOML table");
    for (const auto& item : value.as_table()) {
        if (!allowed.count(item.first)) {
            throw std::runtime_error("unknown " + section + " setting: " + item.first);
        }
    }
}

double number(const toml::value& table, const std::string& key) {
    const auto& v = table.at(key);
    double out{};
    if (v.is_floating()) out = v.as_floating();
    else if (v.is_integer()) out = static_cast<double>(v.as_integer());
    else throw std::runtime_error(key + " must be a number");
    if (!std::isfinite(out)) throw std::runtime_error(key + " must be finite");
    return out;
}

double number_or(const toml::value& table, const std::string& key, double fallback) {
    if (!table.contains(key)) return fallback;
    return number(table, key);
}

}  // namespace

MotionConfig MotionConfig::load(const std::string& path) {
    MotionConfig c;
    const auto root = toml::parse(path);

    if (root.contains("robot")) {
        const auto& robot = root.at("robot");
        reject_unknown(robot, {"urdf", "self_collision_check"}, "robot");
        if (robot.contains("urdf")) {
            const auto file = toml::find<std::string>(robot, "urdf");
            if (file.find_first_not_of(" \t\r\n") == std::string::npos || file.find('\0') != std::string::npos)
                throw std::runtime_error("robot.urdf requires a non-empty file name");
            c.urdf = (std::filesystem::absolute(path).parent_path() / file).lexically_normal().string();
        }
        if (robot.contains("self_collision_check"))
            c.self_collision_check = toml::find<bool>(robot, "self_collision_check");
        if (c.self_collision_check && c.urdf.empty())
            throw std::runtime_error("robot.self_collision_check requires robot.urdf");
    }

    if (root.contains("dds")) {
        const auto& dds = root.at("dds");
        reject_unknown(dds, {"interfaces"}, "dds");
        c.interfaces = toml::find_or<std::vector<std::string>>(dds, "interfaces", c.interfaces);
        if (c.interfaces.empty() ||
            std::any_of(c.interfaces.begin(), c.interfaces.end(),
                        [](const auto& name) { return name.empty(); })) {
            throw std::runtime_error("dds.interfaces must contain at least one interface name");
        }
    }

    if (root.contains("control")) {
        const auto& control = root.at("control");
        reject_unknown(
            control,
            {"hz", "stand_duration_seconds", "stand_tolerance_rad",
             "ankle_pitch_limit_rad", "ankle_roll_limit_rad"},
            "control");
        c.control_hz = number_or(control, "hz", c.control_hz);
        c.reset_seconds = number_or(control, "stand_duration_seconds", c.reset_seconds);
        c.reset_tolerance = number_or(control, "stand_tolerance_rad", c.reset_tolerance);
        const auto ankle_limit = [&](const char* key) -> std::optional<double> {
            if (!control.contains(key)) return std::nullopt;
            const double value = number(control, key);
            if (value <= 0.0) throw std::runtime_error(std::string(key) + " must be positive");
            return value;
        };
        c.ankle_limits.pitch_limit = ankle_limit("ankle_pitch_limit_rad");
        c.ankle_limits.roll_limit = ankle_limit("ankle_roll_limit_rad");
        if (c.control_hz <= 0.0 || c.reset_seconds <= 0.0 || c.reset_tolerance <= 0.0) {
            throw std::runtime_error("control settings must be positive and finite");
        }
    }

    if (root.contains("joints") || root.contains("ankles")) {
        throw std::runtime_error("joint configuration belongs in motor driver hardware.toml");
    }
    if (root.contains("stand")) {
        const auto& stand = root.at("stand");
        reject_unknown(stand, {"position"}, "stand");
        if (stand.contains("position")) {
            const auto& position = stand.at("position");
            if (!position.is_table()) {
                throw std::runtime_error("stand.position must be a TOML table");
            }
            for (const auto& entry : position.as_table()) {
                c.stand_by_joint.emplace(entry.first, number(position, entry.first));
            }
        }
    }
    if (root.contains("gains")) {
        const auto& gains = root.at("gains");
        if (!gains.is_table()) {
            throw std::runtime_error("gains must be a TOML table");
        }
        for (const auto& entry : gains.as_table()) {
            const auto& joint_name = entry.first;
            const auto& row = entry.second;
            reject_unknown(row, {"kp", "kd"}, "gains." + joint_name);
            if (!row.contains("kp") || !row.contains("kd")) {
                throw std::runtime_error("gains." + joint_name + " requires both kp and kd");
            }
            const double kp = number(row, "kp");
            const double kd = number(row, "kd");
            if (kp < 0.0 || kd < 0.0) {
                throw std::runtime_error("gains." + joint_name + " kp/kd must be non-negative");
            }
            c.gains_by_joint.emplace(joint_name, JointGain{kp, kd});
        }
    }
    return c;
}

void MotionConfig::bind_model(RobotModel topology) {
    stand_position.clear();
    default_kp.clear();
    default_kd.clear();
    default_gains_issue.clear();
    stand_position.reserve(topology.joint_count());
    default_kp.reserve(topology.joint_count());
    default_kd.reserve(topology.joint_count());
    std::vector<std::string> missing_gains;
    std::vector<std::string> over_limit_builtin;
    for (const auto& joint : topology.joints()) {
        if (load_joint) {
            const auto settings = load_joint(joint.name);
            if (settings.stand_position) stand_by_joint.emplace(joint.name, *settings.stand_position);
            if (settings.gains) gains_by_joint.emplace(joint.name, *settings.gains);
        }
        const auto stand_entry = stand_by_joint.find(joint.name);
        const double position = stand_entry == stand_by_joint.end() ? 0.0 : stand_entry->second;
        if (!std::isfinite(position) || position < joint.lower_position || position > joint.upper_position) {
            throw std::runtime_error("stand.position for " + joint.name + " is outside joint limits");
        }
        stand_position.push_back(position);

        const auto configured = gains_by_joint.find(joint.name);
        if (configured != gains_by_joint.end()) {
            if (!std::isfinite(configured->second.kp) || !std::isfinite(configured->second.kd) ||
                configured->second.kp < 0.0 || configured->second.kd < 0.0 ||
                configured->second.kp > joint.max_kp || configured->second.kd > joint.max_kd) {
                throw std::runtime_error("[gains] for " + joint.name + " is invalid or exceeds driver max_kp/max_kd");
            }
            default_kp.push_back(configured->second.kp);
            default_kd.push_back(configured->second.kd);
        } else if (const auto builtin = builtin_default_gain(joint.name)) {
            if (builtin->kp > joint.max_kp || builtin->kd > joint.max_kd) {
                over_limit_builtin.push_back(joint.name);
                default_kp.push_back(0.0);
                default_kd.push_back(0.0);
            } else {
                default_kp.push_back(builtin->kp);
                default_kd.push_back(builtin->kd);
            }
        } else {
            missing_gains.push_back(joint.name);
            default_kp.push_back(0.0);
            default_kd.push_back(0.0);
        }
    }
    if (!missing_gains.empty() || !over_limit_builtin.empty()) {
        std::ostringstream msg;
        if (!missing_gains.empty()) {
            msg << "missing default [gains] for active joint(s): ";
            for (std::size_t i = 0; i < missing_gains.size(); ++i) {
                if (i) msg << ", ";
                msg << missing_gains[i];
            }
        }
        if (!over_limit_builtin.empty()) {
            if (!missing_gains.empty()) msg << "; ";
            msg << "built-in default gains exceed driver max_kp/max_kd for joint(s): ";
            for (std::size_t i = 0; i < over_limit_builtin.size(); ++i) {
                if (i) msg << ", ";
                msg << over_limit_builtin[i];
            }
            msg << " (configure [gains] explicitly)";
        }
        default_gains_issue = msg.str();
    }
    model = std::move(topology);
    load_joint = {};
    stand_by_joint.clear();
    gains_by_joint.clear();
}

std::string MotionConfig::default_gains_error() const { return default_gains_issue; }

bool motor_feedback_fresh(const open_bridge::MotorState& state, std::int64_t now, double timeout) {
    return state.motor_count > 0 && state.motor_count <= open_bridge::kMaxMotors &&
           state.feedback_valid && open_bridge::fresh(state.header.monotonic_ns, now, timeout) &&
           state.feedback_mask == open_bridge::motor_mask(state.motor_count) &&
           std::all_of(state.sample_ns.begin(), state.sample_ns.begin() + state.motor_count,
                       [=](std::int64_t stamp) { return open_bridge::fresh(stamp, now, timeout); });
}

std::string position_error(const JointFeedback& feedback, const MotionConfig& config,
                           std::size_t i, const char* cause) {
    const auto& spec = config.model.joint(i);
    const double position = feedback.position[i];
    std::ostringstream reason;
    reason << std::setprecision(12)
           << (std::isfinite(position) ? "joint_position_limit" : "invalid_joint_position")
           << " joint=" << i << " name=" << spec.name << " actual_rad=" << position
           << " lower_rad=" << spec.lower_position << " upper_rad=" << spec.upper_position
           << " cause=" << cause;
    return reason.str();
}

std::string validate_feedback_position(const JointFeedback& feedback, const MotionConfig& config,
                                       PositionWindows* windows, std::int64_t control_start_ns,
                                       bool* outside) {
    if (outside) *outside = false;
    const std::size_t n = config.joint_count();
    if (feedback.joint_count != n) {
        return "joint feedback count mismatch";
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto& spec = config.model.joint(i);
        const auto position = feedback.position[i];
        // Only solved ankle angles carry IK/FK roundoff. Leave the measurements intact.
        const double roundoff = config.model.is_ankle_coupled(i) ? 2.0 * kAnkleFkTolerance : 0.0;
        if (!std::isfinite(feedback.velocity[i]) || !std::isfinite(feedback.effort[i])) {
            return "non-finite joint feedback joint=" + spec.name;
        }
        if (!std::isfinite(position)) return position_error(feedback, config, i, "invalid");
        const double epsilon = roundoff + 8 * std::numeric_limits<double>::epsilon();
        if (position <= spec.lower_position - PositionWindow::margin + epsilon ||
            position >= spec.upper_position + PositionWindow::margin - epsilon) {
            return position_error(feedback, config, i, "hard");
        }
        if (!windows && (position < spec.lower_position - roundoff ||
                         position > spec.upper_position + roundoff)) {
            if (!outside) return position_error(feedback, config, i, "admission");
            *outside = true;
        }
        if (windows && control_start_ns && feedback.sample_ns[i] >= control_start_ns) {
            if (const auto cause = (*windows)[i].observe_soft(position,
                    feedback.sample_ns[i], spec.lower_position, spec.upper_position, roundoff)) {
                return position_error(feedback, config, i, cause);
            }
        }
    }
    return {};
}

std::string validate_target(const InternalJointTarget& t, const MotionConfig& c) {
    const std::size_t n = c.joint_count();
    if (t.ankle_space != AnkleSpace::Joint && t.ankle_space != AnkleSpace::Motor) {
        return "invalid ankle space";
    }
    if (t.header.version != open_bridge::kVersion || t.joint_count != n || t.has_target != 1) {
        return "invalid command version/count";
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto& spec = c.model.joint(i);
        if (!std::isfinite(t.position[i]) || !std::isfinite(t.velocity[i]) ||
            !std::isfinite(t.effort[i]) || !std::isfinite(t.kp[i]) || !std::isfinite(t.kd[i])) {
            return "non-finite command at joint " + spec.name;
        }
        if (std::abs(t.velocity[i]) > spec.velocity_limit ||
            std::abs(t.effort[i]) > spec.torque_limit || t.kp[i] < 0.0 ||
            t.kp[i] > spec.max_kp || t.kd[i] < 0.0 || t.kd[i] > spec.max_kd) {
            return "command outside limits at joint " + spec.name;
        }
    }
    return {};
}

std::string validate_motor_output(const open_bridge::MotorControl& t, const MotionConfig& config) {
    if (!valid_command_mode(t.mode)) {
        return "invalid motor command mode";
    }
    const std::size_t n = config.joint_count();
    for (std::size_t i = 0; i < n; ++i) {
        if (!std::isfinite(t.position[i]) || !std::isfinite(t.velocity[i]) ||
            !std::isfinite(t.effort[i]) || !std::isfinite(t.kp[i]) || !std::isfinite(t.kd[i])) {
            return "non-finite raw motor command at index " + std::to_string(i);
        }
    }
    return {};
}

}  // namespace open_bridge::sdk::internal

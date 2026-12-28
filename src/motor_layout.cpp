#include "detail/motor_layout.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>
#include <string>
#include <unordered_map>

namespace open_bridge::sdk::internal {
namespace {

struct BuiltinAnkleDef {
    const char* name;
    const char* side;
    const char* pitch_joint;
    const char* roll_joint;
    const char* left_motor_joint;
    const char* right_motor_joint;
};

constexpr BuiltinAnkleDef kBuiltinAnkles[] = {
    {"left_ankle", "left", "left_ankle_pitch_joint", "left_ankle_roll_joint",
     "left_ankle_roll_joint", "left_ankle_pitch_joint"},
    {"right_ankle", "right", "right_ankle_pitch_joint", "right_ankle_roll_joint",
     "right_ankle_pitch_joint", "right_ankle_roll_joint"},
};

bool same_layout(const comms::MotorLayoutResponse& a, const comms::MotorLayoutResponse& b) {
    return a.joint_names == b.joint_names && a.signs == b.signs &&
           a.torque_limits == b.torque_limits && a.max_kp == b.max_kp && a.max_kd == b.max_kd &&
           a.lower_positions == b.lower_positions && a.upper_positions == b.upper_positions &&
           a.velocity_limit == b.velocity_limit;
}

}  // namespace

RobotModel decode_motor_layout(const comms::MotorLayoutResponse& response, const AnkleLimits& limits) {
    const std::size_t n = response.joint_names.size();
    if (n == 0 || n > kMaxMotors) {
        throw std::runtime_error("invalid motor layout joint count");
    }
    if (response.signs.size() != n || response.torque_limits.size() != n ||
        response.max_kp.size() != n || response.max_kd.size() != n ||
        response.lower_positions.size() != n || response.upper_positions.size() != n) {
        throw std::runtime_error("inconsistent motor layout array lengths");
    }
    if (!std::isfinite(response.velocity_limit) || response.velocity_limit <= 0.0) {
        throw std::runtime_error("invalid motor layout velocity_limit");
    }

    std::vector<JointSpec> joints;
    joints.reserve(n);
    std::unordered_map<std::string, std::size_t> slots;
    slots.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const auto& name = response.joint_names[i];
        const auto sign = response.signs[i];
        const double torque_limit = response.torque_limits[i];
        const double max_kp = response.max_kp[i];
        const double max_kd = response.max_kd[i];
        const double lower = response.lower_positions[i];
        const double upper = response.upper_positions[i];
        if (name.empty() || !slots.emplace(name, i).second ||
            (sign != 1 && sign != -1) ||
            !std::isfinite(torque_limit) || torque_limit <= 0.0 ||
            !std::isfinite(max_kp) || max_kp <= 0.0 ||
            !std::isfinite(max_kd) || max_kd <= 0.0 ||
            !std::isfinite(lower) || !std::isfinite(upper) || lower >= upper) {
            throw std::runtime_error("invalid motor layout joint: " + name);
        }
        JointSpec joint;
        joint.index = i;
        joint.name = name;
        joint.sign = static_cast<double>(sign);
        joint.torque_limit = torque_limit;
        joint.max_kp = max_kp;
        joint.max_kd = max_kd;
        joint.lower_position = lower;
        joint.upper_position = upper;
        joint.velocity_limit = response.velocity_limit;
        joints.push_back(std::move(joint));
    }

    std::vector<AnkleSpec> ankles;
    // Keep any tighter, possibly asymmetric joint limits supplied by the driver.
    const auto restrict_joint = [&](std::size_t index, std::optional<double> limit) {
        if (!limit) return;
        auto& joint = joints[index];
        joint.lower_position = std::max(joint.lower_position, -*limit);
        joint.upper_position = std::min(joint.upper_position, *limit);
        if (joint.lower_position >= joint.upper_position) {
            throw std::runtime_error("no usable ankle range for " + joint.name);
        }
    };
    for (const auto& def : kBuiltinAnkles) {
        const auto pitch = slots.find(def.pitch_joint);
        const auto roll = slots.find(def.roll_joint);
        if (pitch == slots.end() && roll == slots.end()) continue;
        if (pitch == slots.end() || roll == slots.end()) {
            throw std::runtime_error(std::string("parallel ankle '") + def.name +
                                     "' requires both " + def.pitch_joint + " and " +
                                     def.roll_joint + " to be enabled");
        }
        AnkleSpec spec;
        spec.name = def.name;
        spec.side = def.side;
        spec.pitch_index = pitch->second;
        spec.roll_index = roll->second;
        restrict_joint(spec.pitch_index, limits.pitch_limit);
        restrict_joint(spec.roll_index, limits.roll_limit);
        spec.left_motor_index = slots.at(def.left_motor_joint);
        spec.right_motor_index = slots.at(def.right_motor_joint);
        spec.geometry = (spec.side == "left") ? AnkleGeometry::left_default()
                                              : AnkleGeometry::right_default();
        ankles.push_back(std::move(spec));
    }
    return RobotModel(std::move(joints), std::move(ankles));
}

MotorLayoutClient::MotorLayoutClient(const comms::detail::RobotIo& node, AnkleLimits limits)
    : client_(node.services.client.GetMotorLayout()), limits_(limits), initial_(request()),
      verified_boot_(initial_.boot_id) {}

comms::MotorLayoutResponse MotorLayoutClient::request() {
    std::lock_guard<std::mutex> lock(mutex_);
    using namespace std::chrono_literals;
    const auto response = client_.WaitForServer(10s)
                              ? client_.Call(comms::MotorLayoutRequest{}, 3s)
                              : nullptr;
    if (!response) {
        throw std::runtime_error("motor layout service unavailable: " + client_.LastError());
    }
    if (!response->success || !response->boot_id) {
        throw std::runtime_error("motor layout unavailable: " + response->message);
    }
    return *response;
}

RobotModel MotorLayoutClient::initial_model() const { return decode_motor_layout(initial_, limits_); }

MotorLayout MotorLayoutClient::query() {
    const auto latest = request();
    return {latest.boot_id, decode_motor_layout(latest, limits_)};
}

void MotorLayoutClient::verify_driver(std::uint64_t boot_id) {
    if (matches(boot_id)) return;
    const auto latest = request();
    if (latest.boot_id != boot_id) {
        throw std::runtime_error("motor layout service and status are from different driver instances");
    }
    if (!same_layout(latest, initial_)) {
        throw std::runtime_error("motor layout changed; recreate the Robot before enabling motors");
    }
    verified_boot_.store(boot_id, std::memory_order_relaxed);
}

}  // namespace open_bridge::sdk::internal

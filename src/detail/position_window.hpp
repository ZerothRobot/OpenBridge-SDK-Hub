#pragma once
#include "open_bridge/robot_model.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace open_bridge::sdk::internal {

// Active control only. Each axis times a continuous excursion on one side.
struct PositionWindow {
    static constexpr double margin = 3.14159265358979323846 / 36.0;  // 5 degrees
    static constexpr std::int64_t max_ns = 1'000'000'000;
    std::int64_t since_ns{}, last_ns{};
    bool above{};

    bool expired(std::int64_t now) const {
        return since_ns && now - since_ns >= max_ns;
    }

    const char* observe_soft(double angle, std::int64_t stamp,
                             double lower, double upper, double tolerance) {
        const bool upper_side = angle > upper + tolerance;
        if (!upper_side && angle >= lower - tolerance) {
            since_ns = 0;
            return nullptr;
        }
        if (stamp <= 0 || stamp < last_ns) return "invalid_time";
        if (!since_ns || above != upper_side) since_ns = stamp;
        above = upper_side;
        last_ns = stamp;
        return expired(stamp) ? "soft_timeout" : nullptr;
    }
};

inline double recovery_position(double actual, double goal, const JointSpec& joint) {
    constexpr double inset = PositionWindow::margin / 20;
    if (actual > joint.upper_position) return std::max(goal, joint.upper_position - inset);
    if (actual < joint.lower_position) return std::min(goal, joint.lower_position + inset);
    return actual;
}

// The planner and controller must evaluate the same inward-only ramp.
struct RecoveryPoint {
    double position, velocity, speed_limit;
    bool finished;
};

inline RecoveryPoint recovery_sample(double start, double end, double limit, double t) {
    constexpr double ramp = 0.04;
    const double speed = std::min(2 * PositionWindow::margin, limit);
    const double travel = std::max(ramp, std::abs(end - start) / speed);
    const double remaining = std::max(0., travel + ramp - t);
    const double v = (end - start) / travel;
    const double dt = std::min({t, ramp, remaining});
    const double velocity = v * dt / ramp;
    const double offset = 0.5 * velocity * dt;
    const double position = t < ramp ? start + offset :
                            remaining < ramp ? end - offset : start + v * (t - 0.5 * ramp);
    return {position, velocity, speed, remaining == 0};
}

}  // namespace open_bridge::sdk::internal

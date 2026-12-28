#pragma once

#include "open_bridge/robot_model.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace open_bridge::sdk::internal {

// The incoming position always contains the latest *raw* command. Keep the
// curve independent of the model's action history and any handover blend.
class TargetInterpolator {
    using Positions = std::array<double, kMaxMotors>;
public:
    explicit TargetInterpolator(std::int64_t period_ns) : period_ns_(period_ns) {}

    void sample(Positions& position, std::uint64_t sequence, std::int64_t now,
                const RobotModel& model) {
        if (!sequence_) {
            origin_ = last_ = position;
            sequence_ = sequence;
            start_ = previous_ = now;
            return;
        }
        const auto n = model.joint_count();
        if (sequence != sequence_) {
            // Retarget from the previous control tick, including early frames.
            // After a stall, don't compress the next move into one tick.
            start_ = now - previous_ >= period_ns_ ? now : previous_;
            sequence_ = sequence;
            for (std::size_t i = 0; i < n; ++i) {
                origin_[i] = last_[i];
                const double step = position[i] - last_[i];
                const double limit = model.joint(i).velocity_limit * (period_ns_ * 1e-9);
                // Slopes are in radians per period. Drop outward momentum on
                // reversal. End slope = displacement d; start slope m in [0,2d]
                // gives a monotone cubic. Its peak slope is max(m,(4d-m)/3).
                const double m = std::clamp(step < 0 ? -slope_[i] : slope_[i],
                                            0., std::min(limit, 2. * std::abs(step)));
                const double d = std::min(std::abs(step), (3. * limit + m) * .25);
                delta_[i] = std::copysign(d, step);
                bend_[i] = std::copysign(m, step) - delta_[i];
            }
        }
        previous_ = now;
        const auto elapsed = now - start_;
        const double u = std::min(1., double(elapsed) / period_ns_);
        const double basis = u * (1. - u) * (1. - u);
        const double derivative = (1. - u) * (1. - 3. * u);
        for (std::size_t i = 0; i < n; ++i) {
            position[i] = last_[i] = origin_[i] + u * delta_[i] + basis * bend_[i];
            slope_[i] = elapsed > period_ns_ ? 0. : delta_[i] + derivative * bend_[i];
        }
    }

private:
    std::int64_t period_ns_, start_{}, previous_{};
    std::uint64_t sequence_{};
    Positions origin_{}, last_{}, delta_{}, bend_{}, slope_{};
};

}  // namespace open_bridge::sdk::internal

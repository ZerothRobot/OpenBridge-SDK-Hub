#include "open_bridge/internal/pose_planner.hpp"
#include "detail/position_window.hpp"
#include "detail/pose_geometry.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace open_bridge::sdk::internal {
namespace {
constexpr double degree = PosePlanner::via_tolerance;
}  // namespace

PosePlanner::PosePlanner(const RobotModel& model, const std::string& description)
    : geometry_(std::make_shared<PoseGeometry>(description, model)), model_(model),
      joints_(model.joint_count()), sample_(model.joint_count()) {
    for (const auto& a : model.ankles())
        ankles_.push_back({a.pitch_index, a.roll_index, ParallelAnkle(a.geometry)});
}

const char* PosePlanner::evaluate(const double* values, bool motor, bool limits, bool allow_uncross) {
    geometry_->hit = geometry_->crossed = nullptr;
    std::copy_n(values, joints_.size(), joints_.begin());
    for (double q : joints_)
        if (!std::isfinite(q)) return "non-finite pose";
    try {
        for (const auto& a : ankles_) {
            if (motor) {
                const auto q = a.solver.fk({values[a.pitch], values[a.roll]});
                joints_[a.pitch] = q.pitch;
                joints_[a.roll] = q.roll;
            } else if (limits) {
                a.solver.ik({values[a.pitch], values[a.roll]});
            }
        }
        if (limits) {
            for (std::size_t i = 0; i < joints_.size(); ++i) {
                const auto& spec = model_.joint(i);
                if (joints_[i] < spec.lower_position || joints_[i] > spec.upper_position)
                    return "path outside joint limits";
            }
        }
        if (auto why = geometry_->collision(joints_)) return why;
        return geometry_->crossed && !allow_uncross ? "link order violated" : nullptr;
    } catch (const std::exception&) {
        return "pose kinematics failed";
    }
}

const char* PosePlanner::posture(const JointVector& joints, bool allow_uncross) {
    if (joints.size() != joints_.size()) return "wrong joint count";
    return evaluate(joints.data(), false, false, allow_uncross);
}

const char* PosePlanner::check(const double* q, bool first_segment) {
    return evaluate(q, motors_, false, first_segment && uncross_);
}

bool PosePlanner::matches_start(const double* q) const {
    if (start_.empty()) return false;
    for (std::size_t i = 0; i < start_.size(); ++i)
        if (!(std::abs(q[i] - start_[i]) <= (geometry_->linear[i] ? .001 : degree))) return false;
    return true;
}

const char* PosePlanner::sweep(const JointVector& a, const JointVector& b, bool first_segment) {
    // Sample by displacement along exactly the same locus as the quintic.
    int steps = 2;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const double distance = std::abs(b[i]-a[i]) / (geometry_->linear[i] ? .001 : .5 * degree);
        if (!std::isfinite(distance) || distance > 4096) return "invalid path travel";
        steps = std::max(steps, 2 * static_cast<int>(std::ceil(distance * .5)));
    }
    bool separating = first_segment && uncross_;
    double previous = -std::numeric_limits<double>::infinity();
    for (int i = 0; i <= steps; ++i) {
        const double t = double(i) / steps;
        for (std::size_t j = 0; j < a.size(); ++j)
            sample_[j] = i == steps ? b[j] : a[j] + t * (b[j] - a[j]);
        if (auto why = evaluate(sample_.data(), motors_, true, separating)) return why;
        if (separating) {
            if (geometry_->gap < previous - 1e-6) return "link order getting worse";
            previous = geometry_->gap;
            separating = geometry_->crossed != nullptr;
        }
    }
    return separating ? "link order violated" : nullptr;
}

const char* PosePlanner::plan(const JointVector& start, const JointVector& goal, Use use) {
    via_.clear();
    start_.clear();
    motors_ = use == Use::AlignMotors;
    uncross_ = false;
    if (start.size() != joints_.size() || goal.size() != start.size()) return "wrong joint count";
    if (auto why = evaluate(goal.data(), motors_, true)) return why;
    if (auto why = evaluate(start.data(), motors_, false, use != Use::Jog)) return why;
    JointVector from = start;
    if (use == Use::Stand) {
        // Mirror the existing inward-only recovery before the reset proper.
        for (std::size_t i = 0; i < from.size(); ++i) {
            const auto& spec = model_.joint(i);
            const double margin = geometry_->linear[i] ? 0. : PositionWindow::margin;
            if (from[i] > spec.upper_position + margin ||
                from[i] < spec.lower_position - margin) return "outside recovery range";
            from[i] = recovery_position(from[i], goal[i], spec);
        }
        if (from != start) {
            // At most 10 degrees/s, so 20 ms samples advance at most 0.2 degree.
            for (int ms = 0; ms <= PositionWindow::max_ns / 1000000; ms += 20) {
                bool done = true;
                for (std::size_t i = 0; i < from.size(); ++i) {
                    const auto pt = recovery_sample(start[i], from[i], model_.joint(i).velocity_limit, ms * .001);
                    sample_[i] = pt.position;
                    done &= pt.finished;
                }
                if (auto why = evaluate(sample_.data(), false, false, use != Use::Jog)) return why;
                if (done) break;
            }
        }
    }
    uncross_ = geometry_->crossed != nullptr;
    const auto direct = uncross_ ? "link order violated" : sweep(from, goal);
    if (!direct) {
        start_ = start;
        return nullptr;
    }
    // A jog must never move an unselected joint. Never detour around a
    // failed limit/IK check or a colliding endpoint.
    const auto* pair = geometry_->crossed ? geometry_->crossed : geometry_->hit;
    if (use == Use::Jog || !pair) return direct;

    // First try changing just the order of motion on the two affected branches.
    // Only then try small excursions. Both segments must pass the same checks.
    constexpr int max_attempts = 24;
    int attempts = 0;
    const auto try_via = [&](const JointVector& q) {
        if (q == from || q == goal || attempts >= max_attempts) return false;
        ++attempts;
        if (evaluate(q.data(), motors_, true) || sweep(from, q, true) || sweep(q, goal)) return false;
        via_ = q;
        start_ = start;
        return true;
    };
    const auto& a = pair->first;
    const auto& b = pair->second;
    JointVector q(from.size());
    for (std::size_t i = 0; i < std::max(a.size(), b.size()); ++i) {
        for (bool early : {true, false}) {
            q = early ? from : goal;
            const auto& other = early ? goal : from;
            if (i < a.size()) q[a[i]] = other[a[i]];
            if (i < b.size()) q[b[i]] = other[b[i]];
            if (try_via(q)) return nullptr;
        }
    }
    for (const auto* branch : {&a, &b}) {
        for (const auto j : *branch) {
            if (attempts >= max_attempts) return direct;
            const auto& spec = model_.joint(j);
            const double delta = std::min(.1 * (spec.upper_position - spec.lower_position),
                                          geometry_->linear[j] ? .05 : 12.*degree);
            for (std::size_t i = 0; i < q.size(); ++i) q[i] = .5 * (from[i] + goal[i]);
            for (double sign : {1.,-1.}) {
                q[j] = .5 * (from[j] + goal[j]) + sign * delta;
                if (try_via(q)) return nullptr;
            }
        }
    }
    return direct;
}

}  // namespace open_bridge::sdk::internal

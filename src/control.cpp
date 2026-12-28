#include "detail/control.hpp"
#include "open_bridge/logging.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace open_bridge::sdk::internal {

Control::Control(const MotionConfig& c, Motion& b) : config_(c), broker_(b) {}

Control::~Control() { shutdown(); }

bool Control::ready(const Snapshot& s, bool require_imu, std::int64_t now) const {
    return armed_ && !s.safety.fault && motor_boot_ == s.motor.header.boot_id &&
           broker_.owns(s.motor) && s.mapping_valid && motor_active(motor_mode(s.motor.mode)) &&
           motor_mode(s.motor.mode) != MotorMode::Enabling &&
           motor_feedback_fresh(s.motor, now, config_.feedback_timeout) &&
           (!require_imu || open_bridge::fresh(s.imu.header.monotonic_ns, now, config_.feedback_timeout));
}

void Control::finish_reset(bool success, const std::string& message) {
    path_.reset();
    approaching_via_ = false;
    if (reset_completion_) {
        logging::write(success ? logging::Level::Info : logging::Level::Warn, "pose",
                       "event=pose_result success=" + std::to_string(success) + " message=" + message);
        reset_completion_->set_value({success, message});
        reset_completion_.reset();
    }
}

void Control::issue_locked(const std::string& message) {
    if (control_issue_) return;
    control_issue_ = true;
    logging::error("control", "event=control_suspended reason=" + message + " action=idle");
}

void Control::idle_locked(const std::string& message) {
    targets_enabled_ = false;
    requires_imu_ = false;
    mode_ = Mode::Idle;
    target_ = {};
    last_sent_.has_target = 0;
    broker_.stop_targets();
    finish_reset(false, message);
    message_ = message;
}

bool Control::arm(bool enabled) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (enabled && stopped_) return false;
    const auto snap = broker_.snapshot();
    if (enabled && armed_ && motor_boot_ == snap.motor.header.boot_id) return true;
    targets_enabled_ = false;
    idle_locked(enabled ? "enabled; idle" : "disabled/preempted");
    if (armed_ != enabled) {
        logging::info("control", "event=control_armed enabled=" + std::to_string(enabled));
    }
    armed_ = enabled;
    motor_boot_ = enabled ? snap.motor.header.boot_id : 0;
    return true;
}

Reply Control::start(bool require_imu) {
    std::lock_guard<std::mutex> lock(mutex_);
    return start_locked(require_imu);
}

Reply Control::begin_handover(std::chrono::milliseconds duration) {
    using namespace std::chrono;
    std::lock_guard<std::mutex> lock(mutex_);
    if (duration.count() <= 0 || duration > duration_cast<milliseconds>(nanoseconds::max()))
        return {false, "handover requires a positive duration representable in nanoseconds"};
    if (stopped_ || reset_completion_ || (mode_ != Mode::Manual && mode_ != Mode::Hold) ||
        !last_sent_.has_target || last_sent_.recovering)
        return {false, "handover requires a published target or completed hold"};
    const auto s = broker_.snapshot();
    const auto now = monotonic_ns();
    if (!ready(s, requires_imu_, now) ||
        (mode_ == Mode::Manual && (!s.target.has_target || now >= s.target.valid_until_ns)) ||
        (last_sent_.valid_until_ns && now >= last_sent_.valid_until_ns))
        return {false, "handover requires fresh feedback and a live target"};
    const auto safety = broker_.prepare_execution();
    if (!safety.success) return safety;

    // Invalidate in-flight inference. Re-selecting a model before its first
    // frame must not restart the gap timer.
    const auto pending_deadline = mode_ == Mode::Hold ? target_.valid_until_ns : 0;
    target_ = last_sent_;
    target_.target_sequence = 0;
    target_.mode = MotorMode::Holding;
    if (pending_deadline) target_.valid_until_ns = pending_deadline;
    if (!target_.valid_until_ns)
        target_.valid_until_ns = now + std::int64_t(config_.command_timeout * 1e9);
    broker_.stop_targets(TargetHandover{target_, duration_cast<nanoseconds>(duration).count()});
    targets_enabled_ = false;
    mode_ = Mode::Hold;
    message_ = "waiting for first handover target";
    return {true, message_};
}

Reply Control::start_locked(bool require_imu) {
    if (stopped_) return {false, "control is stopped"};
    if (mode_ == Mode::Reset) {
        return {false, "stop the active reset before starting joint targets"};
    }
    const auto opened = broker_.start_targets();
    if (!opened.success) return opened;
    if (targets_enabled_) {
        requires_imu_ = requires_imu_ || require_imu;
        return {true, "joint targets already enabled"};
    }
    // Retain explicit Hold during model handover until the new target arrives.
    if (mode_ == Mode::Hold) {
        message_ = "holding during model handover";
    } else {
        mode_ = Mode::Idle;
        target_ = {};
        message_ = "joint targets enabled; waiting for a new target";
    }
    requires_imu_ = require_imu || requires_imu_;
    targets_enabled_ = true;
    logging::info("control", "event=target_publication_started");
    return {true, message_};
}

bool Control::targets_enabled() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return targets_enabled_ && !stopped_;
}

void Control::begin_pose(const FixedAxisArray& start, const JointVector& goal, std::int64_t now) {
    transition_start_ = start;
    started_ns_ = now;
    transition_duration_ = config_.reset_seconds * (path_ && !path_->via().empty() ? .5 : 1.);
    for (std::size_t i = 0; i < config_.joint_count(); ++i) {
        transition_target_[i] = goal[i];
        // The quintic peak speed is 1.875 * displacement / duration.
        const double distance = std::abs(goal[i] - start[i]);
        transition_duration_ = std::max(transition_duration_,
            minimum_duration(distance, config_.model.joint(i).velocity_limit));
    }
}

Reply Control::move_to_locked(const JointVector& position, bool reset, std::shared_ptr<PosePlanner> path) {
    if (const auto err = config_.default_gains_error(); !err.empty()) {
        return {false, err};
    }
    const std::size_t n = config_.joint_count();
    if (position.size() != n) {
        return {false, "pose target size (" + std::to_string(position.size()) +
                           ") != active joint count (" + std::to_string(n) + ")"};
    }
    for (std::size_t i = 0; i < n; ++i) {
        const auto& spec = config_.model.joint(i);
        if (!std::isfinite(position[i]) || position[i] < spec.lower_position ||
            position[i] > spec.upper_position) {
            return {false, "pose target outside joint limits at joint " + spec.name};
        }
    }
    if (stopped_) return {false, "control is stopped"};
    const bool can_recover = reset && mode_ == Mode::Idle && !targets_enabled_;
    const auto safety = broker_.prepare_execution(can_recover);
    if (!safety.success) return safety;
    const auto s = broker_.snapshot();
    if (!ready(s, false, monotonic_ns())) {
        return {false, "pose transition requires enabled, fresh motors"};
    }
    bool recovering = false;
    const bool idle = can_recover && motor_mode(s.motor.mode) == MotorMode::Enabled;
    const auto admission = validate_feedback_position(s.joints, config_, nullptr, 0,
                                                        idle ? &recovering : nullptr);
    if (!admission.empty()) return {false, admission};
    FixedAxisArray waypoint = s.joints.position;
    if (recovering) {
        // Only move out-of-range joints. Never pass the requested stand position.
        for (std::size_t i = 0; i < n; ++i)
            waypoint[i] = recovery_position(waypoint[i], position[i], config_.model.joint(i));
        try {
            for (const auto& ankle : config_.model.ankles()) {
                ParallelAnkle(ankle.geometry).ik({waypoint[ankle.pitch_index], waypoint[ankle.roll_index]});
            }
        } catch (const std::exception& e) {
            return {false, e.what()};
        }
    }
    if (path && (!path->matches_start(s.joints.position.data()) ||
                 path->check(s.joints.position.data(), true)))
        return {false, "pose changed after path check"};
    targets_enabled_ = false;
    idle_locked("moving to requested pose");
    path_ = std::move(path);
    approaching_via_ = path_ && !path_->via().empty();
    mode_ = Mode::Reset;
    begin_pose(s.joints.position, approaching_via_ ? path_->via() : position, monotonic_ns());
    if (recovering) transition_target_ = waypoint;
    target_ = {};
    target_.has_target = 1;
    target_.recovering = recovering;
    target_.joint_count = static_cast<std::uint32_t>(n);
    target_.mode = MotorMode::Resetting;
    std::copy_n(config_.default_kp.begin(), n, target_.kp.begin());
    std::copy_n(config_.default_kd.begin(), n, target_.kd.begin());
    std::ostringstream event;
    event << "event=pose_started duration_s=" << transition_duration_
          << " detour=" << approaching_via_
          << " tolerance_rad=" << config_.reset_tolerance << " recovery=" << recovering;
    logging::info("pose", event.str());
    return {true, "pose trajectory started"};
}

Control::PoseTask Control::move_to_async(const JointVector& position, bool reset,
                                          std::shared_ptr<PosePlanner> path) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto completion = std::make_shared<std::promise<ActionResult>>();
    const auto reply = move_to_locked(position, reset, std::move(path));
    if (!reply.success) {
        completion->set_value({false, reply.message});
    } else {
        reset_completion_ = completion;
    }
    return completion;
}

void Control::cancel(const PoseTask& task) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!stopped_ && task && reset_completion_ == task) (void)stop_locked(StopMode::Idle);
}

Reply Control::stop_locked(StopMode mode) {
    if (targets_enabled_ || mode_ != Mode::Idle) {
        logging::info("control",
                      std::string("event=target_publication_stop_requested mode=") +
                          (mode == StopMode::Hold ? "hold" : "idle"));
    }
    targets_enabled_ = false;
    if (mode == StopMode::Hold) {
        if (const auto err = config_.default_gains_error(); !err.empty()) {
            idle_locked("hold unavailable without default gains; idle");
            return {false, err};
        }
        const auto safety = broker_.prepare_execution();
        if (!safety.success) return safety;
        const auto s = broker_.snapshot();
        idle_locked("hold current joint pose");
        if (!ready(s, false, monotonic_ns())) {
            return {false, "hold requires enabled, fresh motors; idle"};
        }
        const std::size_t n = config_.joint_count();
        target_ = {};
        target_.has_target = 1;
        target_.joint_count = static_cast<std::uint32_t>(n);
        target_.mode = MotorMode::Holding;
        target_.position = s.joints.position;
        std::copy_n(config_.default_kp.begin(), n, target_.kp.begin());
        std::copy_n(config_.default_kd.begin(), n, target_.kd.begin());
        mode_ = Mode::Hold;
        return {true, message_};
    }
    idle_locked("joint targets stopped; idle");
    return {true, message_};
}

Reply Control::stop(StopMode mode) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) return {mode == StopMode::Idle, "control already stopped"};
    return stop_locked(mode);
}

// Recovery must finish within the same one-second limit as any active excursion.
bool Control::retreat(const JointFeedback& feedback, std::int64_t now) {
    constexpr double feedback_timeout_s = 0.050;
    const double t = (now - started_ns_) * 1e-9;
    if (now - started_ns_ >= PositionWindow::max_ns) {
        broker_.protect("joint recovery timeout");
        idle_locked("joint recovery timeout");
        return false;
    }
    bool finished = true;
    for (std::size_t i = 0; i < config_.joint_count(); ++i) {
        if (!open_bridge::fresh(feedback.sample_ns[i], now, feedback_timeout_s)) {
            broker_.protect("stale joint feedback during recovery");
            idle_locked("stale joint feedback during recovery");
            return false;
        }
        const auto& joint = config_.model.joint(i);
        const double delta = transition_target_[i] - transition_start_[i];
        const auto point = recovery_sample(transition_start_[i], transition_target_[i], joint.velocity_limit, t);
        target_.position[i] = point.position;
        target_.velocity[i] = point.velocity;
        // Never pull an axis back out if it moves inward faster than the ramp.
        if (delta * (feedback.position[i] - target_.position[i]) > 0) {
            target_.position[i] = feedback.position[i];
            target_.velocity[i] = 0;
        }
        if (!point.finished || feedback.sample_ns[i] < started_ns_ ||
            (delta != 0 && std::abs(feedback.velocity[i]) > 0.1 * point.speed_limit)) finished = false;
    }
    bool outside = false;
    if (finished && validate_feedback_position(feedback, config_, nullptr, 0, &outside).empty() && !outside) {
        target_.recovering = false;
        begin_pose(feedback.position, approaching_via_ ? path_->via() : config_.stand_position, now);
        logging::info("pose", "event=joint_recovery_complete");
        return true;
    }
    return false;
}

InternalJointTarget Control::select_target_locked(const Snapshot& s, std::int64_t now) {
    if (!armed_) return {};
    if (s.safety.fault) {
        idle_locked("motion safety fault; targets stopped");
        armed_ = false;
        targets_enabled_ = false;
        return {};
    }
    if (mode_ == Mode::Hold && target_.valid_until_ns && now >= target_.valid_until_ns) {
        issue_locked("handover target timeout");
        idle_locked("handover timed out; idle");
        return {};
    }
    if (targets_enabled_ && s.target.has_target && now < s.target.valid_until_ns &&
        (mode_ == Mode::Hold || mode_ == Mode::Idle)) {
        mode_ = Mode::Manual;
        message_ = "following live targets";
    }
    if (mode_ != Mode::Idle && !ready(s, requires_imu_, now)) {
        issue_locked("sensor/driver unavailable");
        idle_locked("sensor/driver unavailable; idle");
    }
    if (armed_ && (s.motor.header.boot_id != motor_boot_ || !motor_active(motor_mode(s.motor.mode)))) {
        armed_ = false;
        targets_enabled_ = false;
        idle_locked("motor session ended");
        return {};
    }
    InternalJointTarget send{};
    if (mode_ == Mode::Reset) {
        if (path_ && path_->check(s.joints.position.data(), approaching_via_)) {
            idle_locked("pose collision during reset");
            return {};
        }
        if (target_.recovering && !retreat(s.joints, now)) {
            if (path_ && path_->check(target_.position.data(), approaching_via_))
                idle_locked("pose collision during recovery");
            return target_;
        }
        const std::size_t n = config_.joint_count();
        const double t = (now - started_ns_) * 1e-9;
        const double u = std::clamp(t / transition_duration_, 0.0, 1.0);
        const double blend = quintic_blend(u);
        const double speed = quintic_rate(u, transition_duration_);
        for (std::size_t i = 0; i < n; ++i) {
            target_.position[i] =
                transition_start_[i] + blend * (transition_target_[i] - transition_start_[i]);
            target_.velocity[i] = speed * (transition_target_[i] - transition_start_[i]);
        }
        if (path_ && path_->check(target_.position.data(), approaching_via_)) {
            idle_locked("pose collision during reset");
            return {};
        }
        send = target_;
        double error = 0.0;
        for (std::size_t i = 0; i < n; ++i) {
            error = std::max(error, std::abs(s.joints.position[i] - transition_target_[i]));
        }
        const double tolerance = approaching_via_ ? std::min(config_.reset_tolerance, PosePlanner::via_tolerance)
                                                  : config_.reset_tolerance;
        if (u >= 1.0 && error <= tolerance) {
            if (approaching_via_) {
                // Do not cut the corner before feedback reaches the checked waypoint.
                approaching_via_ = false;
                begin_pose(target_.position, config_.stand_position, now);
                return send;
            }
            mode_ = Mode::Hold;
            target_.mode = MotorMode::Holding;
            send = target_;
            message_ = "pose reached; waiting for driver holding state";
        } else if (t > transition_duration_ + 1.0) {
            issue_locked("pose not reached before deadline");
            idle_locked("pose not reached before deadline; idle");
            send = {};
        }
    } else if (mode_ == Mode::Hold) {
        send = target_;
    } else if (mode_ == Mode::Manual) {
        if (s.target.has_target && now < s.target.valid_until_ns) {
            send = s.target;
        } else if (!s.target.has_target) {
            mode_ = Mode::Idle;
            target_ = {};
            requires_imu_ = false;
            message_ = "target source stopped; idle";
        } else {
            issue_locked("manual command expired");
            idle_locked("manual command expired; idle");
        }
    }
    return send;
}

InternalJointTarget Control::tick() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) return {};
    const auto s = broker_.snapshot();
    const auto now = monotonic_ns();
    const bool waiting_for_target = mode_ == Mode::Hold && target_.valid_until_ns;
    auto& send = last_sent_;
    send = select_target_locked(s, now);
    const bool awaiting_hold = mode_ == Mode::Hold && reset_completion_;
    const bool holding = motor_mode(s.motor.mode) == MotorMode::Holding;
    if (awaiting_hold && !holding && (now - started_ns_) * 1e-9 > transition_duration_ + 1.0) {
        idle_locked("driver did not confirm holding; idle");
        send = {};
    }
    try {
        if (!broker_.publish(send)) send = {};
        if (waiting_for_target && !send.has_target && mode_ != Mode::Idle)
            idle_locked("handover interrupted before publication; idle");
        if (send.has_target && control_issue_) {
            control_issue_ = false;
            logging::info("control", "event=control_target_recovered valid_target=1");
        }
        if (awaiting_hold && holding) {
            message_ = "pose reached; holding";
            finish_reset(true, message_);
        }
    } catch (const std::exception& e) {
        broker_.protect(std::string("control execution failed: ") + e.what());
        issue_locked(std::string("command rejected: ") + e.what());
        idle_locked(std::string("command rejected; idle: ") + e.what());
        send = {};
    }
    return send;
}

std::pair<std::string, std::string> Control::status() const {
    std::lock_guard<std::mutex> lock(mutex_);
    static constexpr const char* kModes[] = {"idle", "manual", "hold", "reset"};
    return {kModes[int(mode_)], message_};
}

void Control::shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopped_) return;
    stopped_ = true;
    targets_enabled_ = false;
    idle_locked("sdk shutdown");
}

}  // namespace open_bridge::sdk::internal

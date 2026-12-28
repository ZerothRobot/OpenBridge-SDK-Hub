#include "detail/motion.hpp"
#include "open_bridge/logging.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>
#include <sstream>

namespace open_bridge::sdk::internal {
namespace {

constexpr auto kShutdownDisableTimeout = std::chrono::milliseconds(500);

const char* op_name(DriverOp op) {
    switch (op) {
    case DriverOp::Enable: return "enable";
    case DriverOp::Disable: return "disable";
    case DriverOp::PowerOn: return "power_on";
    case DriverOp::PowerOff: return "power_off";
    case DriverOp::ReadParameter: return "read_parameter";
    case DriverOp::WriteParameter: return "write_parameter";
    case DriverOp::ResetDevice: return "reset_device";
    }
    return "unknown";
}

void fill_joint_state(comms::JointState& out, const FixedAxisArray& pos, const FixedAxisArray& vel,
                      const FixedAxisArray& eff, std::size_t count, const Header& h) {
    if (h.stamp_ns > 0) {
        out.header.stamp.sec = static_cast<std::int32_t>(h.stamp_ns / 1000000000LL);
        out.header.stamp.nanosec = static_cast<std::uint32_t>(h.stamp_ns % 1000000000LL);
    } else {
        out.header.stamp.sec = 0;
        out.header.stamp.nanosec = 0;
    }
    out.position.assign(pos.begin(), pos.begin() + count);
    out.velocity.assign(vel.begin(), vel.begin() + count);
    out.effort.assign(eff.begin(), eff.begin() + count);
}

void log_delivery(bool ok, bool& failed, const char* channel) {
    if (ok == !failed) return;
    failed = !ok;
    if (failed) logging::error("transport", std::string("event=publish_failed channel=") + channel);
    else logging::info("transport", std::string("event=publish_recovered channel=") + channel);
}

}  // namespace

Motion::Motion(const MotionConfig& c, const comms::detail::RobotIo& node, MotorLayoutClient& layout)
    : config_(c),
      mapping_(c),
      session_(new_id()),
      layout_(layout),
      data_(c, node, mapping_, layout),
      maintenance_(node.services.client.MotorMaintenance()),
      enable_(node.services.client.EnableMotors()),
      disable_(node.services.client.DisableMotors()),
      power_(node.services.client.SetMotorPower()) {
    joint_message_.header.frame_id = "base_link";
    joint_message_.name = config_.model.joint_names();
    if (c.public_endpoints) {
        joint_feedback_ = node.channels.publisher.JointFeedback();
        joint_target_ = node.channels.publisher.JointTarget();
        target_message_ = joint_message_;
    }
}

Motion::~Motion() {
    stop();
    {
        std::lock_guard<std::mutex> lock(protection_mutex_);
        if (protection_.valid()) protection_.wait();
    }
    data_.close();
    power_.Close();
    enable_.Close();
    disable_.Close();
    maintenance_.Close();
}

void Motion::observe_status(Robot::StatusCallback callback) {
    if (!callback) {
        data_.observe_status({});
        return;
    }
    data_.observe_status([this, cb = std::move(callback)] { cb(device_status()); });
}

bool Motion::wait_feedback(Measurements& out, std::chrono::milliseconds timeout) {
    // A recycled thread ID must not inherit another reader's last frame.
    static thread_local const auto reader = std::make_shared<FeedbackReader>();
    std::unique_lock<std::mutex> lock(data_.mutex_);
    const auto& motor = data_.state_.motor;
    const auto [it, inserted] = feedback_readers_.try_emplace(
        reader, FeedbackCursor{motor.header.boot_id, motor.feedback_sequence});
    if (inserted) {
        for (auto i = feedback_readers_.begin(); i != feedback_readers_.end();) {
            if (i->first.expired()) i = feedback_readers_.erase(i);
            else ++i;
        }
    }
    auto& last = it->second;
    const bool ready = data_.changed_.wait_for(lock, timeout, [&] {
        return stopping_ || ((motor.header.boot_id != last.boot || motor.feedback_sequence != last.sequence) &&
                             data_.state_.mapping_valid &&
                             motor_feedback_fresh(motor, monotonic_ns(), config_.feedback_timeout));
    });
    if (!ready || stopping_) return false;
    data_.copy_locked(out);
    last = {motor.header.boot_id, motor.feedback_sequence};
    return true;
}

Snapshot Motion::snapshot() const {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    Snapshot out;
    data_.copy_locked(out);
    out.target = target_;
    out.safety = safety_;
    out.targets_enabled = targets_enabled_ && !stopping_ && !safety_.fault;
    out.command_error = data_.mapping_error_.empty() ? command_error_ : data_.mapping_error_;
    return out;
}

DeviceStatus Motion::device_status(std::string* driver_detail) const {
    auto s = snapshot();
    if (driver_detail) *driver_detail = std::move(s.safety.driver_detail);
    DeviceStatus out;
    out.motor.boot_id = s.motor_status.header.boot_id;
    out.motor.owner_session = s.motor_status.owner_session;
    out.motor.activation_id = s.motor_status.activation_id;
    out.motor.motor_count = s.motor_status.motor_count;
    out.motor.mode = static_cast<MotorMode>(s.motor_status.mode);
    out.motor.power = static_cast<PowerState>(s.motor_status.power);
    out.motor.local_override = static_cast<LocalOverride>(s.motor_status.local_override);
    out.motor.fault = static_cast<MotorFault>(s.motor_status.fault);
    out.motor.online_mask = s.motor_status.online_mask;
    out.motor.feedback_mask = s.motor_status.feedback_mask;
    const std::size_t err_count =
        std::min<std::size_t>(s.motor_status.motor_count, s.motor_status.errors.size());
    out.motor.errors.assign(s.motor_status.errors.begin(),
                            s.motor_status.errors.begin() + err_count);
    out.motor.message = s.motor_status.message;

    out.imu.boot_id = s.imu_status.header.boot_id;
    out.imu.state = static_cast<ImuDriverState>(s.imu_status.state);
    out.imu.fault = s.imu_status.fault;
    out.imu.valid_frames = s.imu_status.valid_frames;
    out.imu.invalid_frames = s.imu_status.invalid_frames;
    out.imu.timeouts = s.imu_status.timeouts;
    out.imu.message = s.imu_status.message;

    out.joy.boot_id = s.joy_status.header.boot_id;
    out.joy.state = static_cast<JoyDriverState>(s.joy_status.state);
    out.joy.fault = s.joy_status.fault;
    out.joy.message = s.joy_status.message;

    out.motion.fault = s.safety.fault;
    out.motion.driver_fault = s.safety.driver_fault;
    out.motion.targets_enabled = s.targets_enabled;
    out.motion.message = s.safety.reason;
    return out;
}

Reply Motion::call(DriverOp op, std::uint32_t motor_index, std::uint32_t address,
                   std::uint32_t value) {
    std::ostringstream details;
    details << " operation=" << op_name(op) << " index=" << motor_index << " address=" << address
            << " value_raw=" << value;
    logging::info("service", "event=service_request" + details.str());
    try {
        const auto result = call_impl(op, motor_index, address, value);
        logging::write(result.success ? logging::Level::Info : logging::Level::Warn, "service",
                       "event=service_result" + details.str() +
                           " success=" + std::to_string(result.success) +
                           " message=" + result.message);
        return result;
    } catch (const std::exception& e) {
        logging::error("service", "event=service_exception" + details.str() + " reason=" + e.what());
        throw;
    }
}

Reply Motion::call_impl(DriverOp op, std::uint32_t motor_index, std::uint32_t address,
                        std::uint32_t value, bool protective) {
    if (op == DriverOp::PowerOn || op == DriverOp::PowerOff) {
        const bool on = op == DriverOp::PowerOn;
        stop_targets();
        std::uint64_t generation{};
        {
            std::lock_guard<std::mutex> lock(data_.mutex_);
            generation = ++lifecycle_generation_;
            monitored_boot_ = 0;
            stop_requested_ = true;
        }
        comms::SetBoolRequest request;
        request.data = on;
        auto response = power_.WaitForServer(std::chrono::seconds(2))
                            ? power_.Call(request, std::chrono::seconds(10))
                            : nullptr;
        std::unique_lock<std::mutex> lock(data_.mutex_);
        if (!response || !response->success) {
            if (generation == lifecycle_generation_) stop_requested_ = false;
            return {false, response ? response->message : power_.LastError()};
        }
        const auto expected = on ? PowerState::On : PowerState::Off;
        const bool confirmed = data_.changed_.wait_for(
            lock, std::chrono::seconds(1),
            [&] { return stopping_ || data_.state_.power == expected; });
        if (generation == lifecycle_generation_) stop_requested_ = false;
        if (!confirmed) {
            return {false, "power service completed but DDS motor/status was not confirmed"};
        }
        if (generation == lifecycle_generation_) {
            stream_enabled_ = false;
            managed_session_ = false;
            targets_enabled_ = false;
            ++target_epoch_;
            clear_safety_locked(on ? "manual_power_on" : "manual_power_off");
        }
        return {!stopping_, response->message};
    }

    if (op == DriverOp::Enable || op == DriverOp::Disable) {
        if (op == DriverOp::Enable) {
            const auto ready = prepare_enable();
            if (!ready.success) return ready;
        }
        std::uint64_t generation{};
        bool shutting_down;
        {
            std::lock_guard<std::mutex> lock(data_.mutex_);
            // A queued protective disable may start after release() handed it the final stop.
            shutting_down = stopping_;
            if (shutting_down && !(protective && op == DriverOp::Disable)) {
                return {false, "sdk shutting down"};
            }
            generation = ++lifecycle_generation_;
            stop_requested_ = (op == DriverOp::Disable);
            if (op == DriverOp::Enable) {
                managed_session_ = true;
            } else {
                targets_enabled_ = false;
                ++target_epoch_;
                monitored_boot_ = 0;
            }
            target_ = {};
            handover_.reset();
            command_barrier_mono_ns_ = monotonic_ns();
            data_.wakeup_.notify();
        }
        // Do not wait for a missing driver to rediscover during process teardown.
        const auto timeout = shutting_down
                                 ? kShutdownDisableTimeout
                                 : std::chrono::duration_cast<std::chrono::milliseconds>(
                                       std::chrono::duration<double>(config_.enable_timeout + 1.0));
        auto& client = op == DriverOp::Enable ? enable_ : disable_;
        auto response = (shutting_down || client.WaitForServer(timeout))
                            ? client.Call(comms::TriggerRequest{}, timeout)
                            : nullptr;
        const bool success = response && response->success;
        const auto message = response ? response->message : client.LastError();
        {
            std::lock_guard<std::mutex> lock(data_.mutex_);
            if (generation == lifecycle_generation_) {
                stop_requested_ = false;
                if (success) stream_enabled_ = (op == DriverOp::Enable);
                if (success && op == DriverOp::Disable) {
                    managed_session_ = false;
                    if (!protective) clear_safety_locked("manual_disable");
                    data_.state_.motor.mode = to_wire(MotorMode::Disabled);
                    data_.state_.motor.owner_session = 0;
                    data_.state_.motor.fault = to_wire(MotorFault::None);
                    target_ = {};
                }
            }
            command_error_ = message;
            data_.wakeup_.notify();
            data_.changed_.notify_all();
        }
        if (!response) return {false, "motor DDS service unavailable: " + message};
        return {success, message};
    }

    comms::MaintenanceRequest request;
    if (op == DriverOp::ReadParameter) {
        request.operation = to_wire(MaintenanceOp::ReadParameter);
    } else if (op == DriverOp::WriteParameter) {
        request.operation = to_wire(MaintenanceOp::WriteParameter);
    } else if (op == DriverOp::ResetDevice) {
        request.operation = to_wire(MaintenanceOp::ResetDevice);
    } else {
        return {false, "unsupported motor operation"};
    }
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        if (stopping_) return {false, "sdk shutting down"};
    }
    request.motor_index = motor_index;
    request.address = address;
    request.value_raw = value;
    if (!maintenance_.WaitForServer(std::chrono::seconds(2))) {
        return {false, maintenance_.LastError()};
    }
    const auto timeout = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::duration<double>(config_.parameter_timeout + 2.0));
    const auto response = maintenance_.Call(request, timeout);
    if (!response) return {false, maintenance_.LastError()};
    const bool success = response->status == to_wire(MaintenanceStatus::Ok);
    return {success, response->message, response->value_raw,
            success && (op == DriverOp::ReadParameter || op == DriverOp::WriteParameter)};
}

bool TargetHandover::apply(InternalJointTarget& next, std::int64_t now) {
    if (!started_ns) started_ns = now;
    const auto elapsed = now - started_ns;
    if (elapsed >= duration_ns) return true;
    const double weight = quintic_blend(double(elapsed) / duration_ns);
    // Keep the new command's sequence, mode and original expiry.
    const auto blend = [&](FixedAxisArray& dst, const FixedAxisArray& src) {
        for (std::size_t i = 0; i < next.joint_count; ++i)
            dst[i] = src[i] + weight * (dst[i] - src[i]);
    };
    blend(next.position, from.position);
    blend(next.velocity, from.velocity);
    blend(next.effort, from.effort);
    blend(next.kp, from.kp);
    blend(next.kd, from.kd);
    return false;
}

Reply Motion::set_target(InternalJointTarget target, std::uint64_t source, std::uint64_t sequence,
                         std::int64_t captured_mono_ns, std::int64_t data_deadline_ns,
                         std::int64_t interpolation_ns) {
    auto error = validate_target(target, config_);
    std::lock_guard<std::mutex> lock(data_.mutex_);
    const auto& motor = data_.state_.motor;
    const auto now = monotonic_ns();
    check_safety_locked(now);
    if (safety_.fault) return {false, "motion safety fault: " + safety_.reason};
    if (stopping_ || !targets_enabled_) return {false, "joint targets are stopped"};

    if (error.empty() && handover_ && target.ankle_space != handover_->from.ankle_space)
        error = "handover requires the same target coordinate space";
    if (error.empty() && handover_ && !handover_->started_ns && now >= handover_->from.valid_until_ns)
        error = "handover target timeout";
    if (error.empty() && data_deadline_ns > 0 && data_deadline_ns <= now) {
        error = "target observation expired";
    }
    if (error.empty() &&
        (!source || !sequence || captured_mono_ns <= command_barrier_mono_ns_ ||
         captured_mono_ns > now + 5000000 ||
         now - captured_mono_ns > std::int64_t(config_.command_timeout * 1e9))) {
        error = "invalid source/sequence or stale command timestamp";
    }
    const auto previous = source_sequences_.find(source);
    const auto reject = [&](const std::string& reason) {
        if (!target_rejected_) {
            target_rejected_ = true;
            logging::warn("target", "event=target_rejected reason=" + reason +
                                        " source=" + std::to_string(source) +
                                        " sequence=" + std::to_string(sequence));
        }
        return Reply{false, reason};
    };
    if (error.empty() && previous != source_sequences_.end() && sequence <= previous->second) {
        return reject("duplicate/out-of-order command");
    }
    if (error.empty() && target_.has_target && now < target_.valid_until_ns &&
        target_source_ != source) {
        error = "another command source is active";
    }
    if (error.empty() && previous == source_sequences_.end() && source_sequences_.size() >= 64) {
        error = "too many command sources";
    }
    if (error.empty() &&
        (motor.owner_session != session_ ||
         !motor_active(motor_mode(motor.mode)) || motor_mode(motor.mode) == MotorMode::Enabling)) {
        error = "motor must be enabled by this sdk session";
    }
    if (!error.empty()) {
        command_error_ = error;
        data_.wakeup_.notify();
        return reject(error);
    }
    if (target_rejected_) {
        target_rejected_ = false;
        logging::info("target", "event=target_recovered valid_target=1");
    }
    if (!interpolation_ns) {
        interpolator_.reset();
    } else if (!interpolator_ || !target_.has_target || now >= target_.valid_until_ns ||
               target_source_ != source || target_.ankle_space != target.ankle_space) {
        interpolator_.emplace(interpolation_ns);
    }
    target.target_sequence = ++target_sequence_;
    source_sequences_[source] = sequence;
    target_source_ = source;
    target.valid_until_ns =
        now + std::int64_t(config_.command_timeout * 1e9) - std::max<std::int64_t>(0, now - captured_mono_ns);
    if (data_deadline_ns > 0) target.valid_until_ns = std::min(target.valid_until_ns, data_deadline_ns);
    target_ = target;
    command_error_.clear();
    return {true, "command accepted for forwarding"};
}

bool Motion::consume_updates() {
    if (!data_.consume_updates()) return false;
    // Status changes must trigger protection without issuing an extra control frame.
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        check_safety_locked(monotonic_ns());
    }
    process_protection();
    return true;
}

bool Motion::publish(InternalJointTarget& target) {
    publish_joint_feedback();

    open_bridge::MotorControl control{};
    std::uint64_t activation_id{};
    bool should_write = false;
    bool publish_target_obs = false;
    JointFeedback joints_copy{};
    AnkleJacobians jacobians_copy;
    open_bridge::MotorState motor_copy{};
    bool has_valid_mapping = false;

    {
        std::unique_lock<std::mutex> lock(data_.mutex_);
        const auto now = monotonic_ns();
        check_safety_locked(now);
        const auto& motor = data_.state_.motor;
        if (safety_.fault) target = {};
        if (stopping_ || !stream_enabled_ || !layout_.matches(motor.header.boot_id) ||
            !motor_active(motor_mode(motor.mode)) ||
            motor_mode(motor.mode) == MotorMode::Enabling ||
            (motor.owner_session && !owns(motor))) {
            lock.unlock();
            process_protection();
            return false;
        }
        if (target.target_sequence) {
            target = (targets_enabled_ && target_.has_target && now < target_.valid_until_ns)
                         ? target_
                         : InternalJointTarget{};
            if (target.has_target && interpolator_)
                interpolator_->sample(target.position, target.target_sequence, now, config_.model);
        }
        // Only blend after resolving the newest accepted target. Never write the
        // blended result back to the input queue or refresh its validity.
        const bool pending_hold = target.mode == MotorMode::Holding && target.valid_until_ns;
        if ((pending_hold && !handover_) ||
            (handover_ && !handover_->started_ns && now >= handover_->from.valid_until_ns)) {
            target = {};
        } else if (handover_ && target.target_sequence && handover_->apply(target, now)) {
            handover_.reset();
        }
        if (target.has_target && !data_.control_start_ns_) {
            // start_control() may have armed an idle session long before its first target.
            if (!target.recovering) {
                const auto error = validate_feedback_position(data_.state_.joints, config_);
                if (!error.empty()) {
                    trip_safety_locked(error, now);
                    lock.unlock();
                    process_protection();
                    return false;
                }
            }
            data_.position_windows_ = {};
            data_.control_start_ns_ = now;
        }
        motor_copy = motor;
        joints_copy = data_.state_.joints;
        jacobians_copy = data_.state_.ankle_jacobians;
        has_valid_mapping = data_.state_.mapping_valid;
        activation_id = data_.state_.motor_status.activation_id;
        should_write = true;
    }

    if (should_write) {
        if (target.has_target) {
            if (!has_valid_mapping) {
                protect("cannot map invalid motor feedback");
                return false;
            }
            try {
                control = mapping_.command(target, joints_copy, jacobians_copy);
            } catch (const std::exception& e) {
                protect(std::string("motor output/kinematics failed: ") + e.what());
                target = {};
                control = {};
            }
        }
        if (!target.has_target) {
            control.mode = to_wire(MotorMode::Enabled);
        }
        control.motor_count = motor_copy.motor_count;
        if (control.motor_count == 0 || control.motor_count > open_bridge::kMaxMotors) {
            protect("invalid motor count from driver");
            return false;
        }
        if (target.has_target && control.motor_count != config_.joint_count()) {
            protect("driver motor_count mismatch with configured joint_count");
            return false;
        }
        const auto seq = ++control_sequence_;
        control.header = header(session_, seq);
        control.target_boot_id = motor_copy.header.boot_id;
        control.session = session_;
        control.target_sequence = seq;
        control.valid_until_ns = control.header.monotonic_ns + std::int64_t(config_.command_timeout * 1e9);

        // Execute transport I/O strictly outside data_.mutex_ (serialized by output_mutex_).
        bool success = false;
        {
            std::lock_guard<std::mutex> output_lock(output_mutex_);
            success = data_.transport_->write(control, activation_id);
            publish_target_obs = success && target.has_target && target.ankle_space == AnkleSpace::Joint &&
                joint_target_ &&
                joint_target_.GetMatchedCount() > 0;
            if (publish_target_obs) {
                fill_joint_state(target_message_, target.position, target.velocity, target.effort,
                                 config_.joint_count(), control.header);
                log_delivery(joint_target_.Write(target_message_), target_failed_, "joint_target");
            }
        }
        if (success) {
            published_commands_.fetch_add(1, std::memory_order_relaxed);
            last_publish_ns_.store(control.header.monotonic_ns, std::memory_order_relaxed);
            if (publish_failed_.exchange(false)) {
                logging::info("transport", "event=publish_recovered channel=motor_control");
            }
        } else {
            publish_failed_ = true;
            protect("motor control publication failed");
            return false;
        }
    }
    process_protection();
    return should_write;
}

void Motion::heartbeat() {
    InternalJointTarget idle{};
    publish(idle);
}

Reply Motion::start_targets() {
    const auto ready = prepare_execution();
    if (!ready.success) return ready;
    std::lock_guard<std::mutex> lock(data_.mutex_);
    if (!targets_enabled_) {
        targets_enabled_ = true;
        ++target_epoch_;
    }
    return {true, "target publication enabled"};
}

void Motion::stop_targets(const std::optional<TargetHandover>& next) {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    targets_enabled_ = false;
    target_ = {};
    handover_ = next;
    ++target_epoch_;
    command_barrier_mono_ns_ = monotonic_ns();
}

bool Motion::targets_enabled() const {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    return targets_enabled_ && !stopping_ && !safety_.fault;
}

std::uint64_t Motion::target_epoch() const {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    return target_epoch_;
}

void Motion::cancel_source(std::uint64_t source) {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    if (target_source_ == source && target_.has_target) {
        target_ = {};
        if (handover_ && handover_->started_ns) handover_.reset();
    }
}

std::optional<std::uint64_t> Motion::attach_enabled_session(bool adopt) {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    const auto& motor = data_.state_.motor;
    if (safety_.fault) return std::nullopt;
    const auto mode = motor_mode(motor.mode);
    const bool owned = owns(motor);
    stream_enabled_ = (adopt || managed_session_ || owned) && layout_.matches(motor.header.boot_id) &&
                      motor_active(mode) && (!motor.owner_session || owned);
    // Session synchronization needs only the owned boot ID, not a copy of all feedback.
    if (owned && motor_active(mode) && mode != MotorMode::Enabling) return motor.header.boot_id;
    return std::nullopt;
}

bool Motion::wait_enabled_session(std::chrono::milliseconds timeout) {
    std::unique_lock<std::mutex> lock(data_.mutex_);
    return data_.changed_.wait_for(lock, timeout, [&] {
        const auto& m = data_.state_.motor;
        return stopping_ || (motor_active(motor_mode(m.mode)) &&
                             motor_mode(m.mode) != MotorMode::Enabling && owns(m) &&
                             data_.state_.mapping_valid);
    }) && !stopping_;
}

void Motion::release() {
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        stopping_ = true;
        const auto& motor = data_.state_.motor;
        if (!motor_active(motor_mode(motor.mode)) ||
            !(owns(motor) || (managed_session_ && !motor.owner_session)) ||
            protection_inflight_) return;
        stream_enabled_ = false;
    }
    const auto result = call_impl(DriverOp::Disable, 0, 0, 0, true);
    if (!result.success) {
        logging::error("safety", "event=shutdown_disable_failed reason=" + result.message);
    }
}

void Motion::stop() {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    stopping_ = true;
    data_.wakeup_.notify();
    data_.changed_.notify_all();
}

void Motion::publish_joint_feedback() {
    if (!joint_feedback_ || joint_feedback_.GetMatchedCount() <= 0) return;
    comms::JointState copy;
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        const auto& s = data_.state_;
        if (!s.mapping_valid || !s.motor.feedback_valid ||
            (s.motor.header.boot_id == feedback_boot_ &&
             s.motor.feedback_sequence == feedback_sequence_)) {
            return;
        }
        feedback_boot_ = s.motor.header.boot_id;
        feedback_sequence_ = s.motor.feedback_sequence;
        copy = joint_message_;
        fill_joint_state(copy, s.joints.position, s.joints.velocity, s.joints.effort,
                         config_.joint_count(), s.joints.header);
    }
    std::lock_guard<std::mutex> output_lock(output_mutex_);
    log_delivery(joint_feedback_.Write(copy), joint_failed_, "joint_feedback");
}

}  // namespace open_bridge::sdk::internal

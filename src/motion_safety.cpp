#include "detail/motion.hpp"
#include "open_bridge/logging.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <cmath>
#include <iomanip>
#include <sstream>

namespace open_bridge::sdk::internal {
namespace {
constexpr auto stale_feedback = "motor feedback stale/offline";

double age_ms(std::int64_t sample, std::int64_t now) {
    return sample ? double(now - sample) / 1e6 : -1.0;
}
}  // namespace

std::string Motion::feedback_safety_error_locked(std::int64_t now, bool running) {
    const auto& s = data_.state_;
    if (!motor_feedback_fresh(s.motor, now, config_.feedback_timeout)) {
        return stale_feedback;
    }
    for (std::size_t i = 0; i < s.motor.motor_count; ++i) {
        if (s.motor.errors[i]) {
            return "motor error index=" + std::to_string(i) +
                   " code=" + std::to_string(s.motor.errors[i]);
        }
    }
    if (!s.mapping_valid) return "joint feedback unavailable: " + data_.mapping_error_;
    if (!data_.position_error_.empty()) return data_.position_error_;
    if (!running) return validate_feedback_position(s.joints, config_);
    if (data_.first_position_) return validate_feedback_position(s.joints, config_, &data_.position_windows_);
    if (!data_.control_start_ns_) return {};
    for (std::size_t i = 0; i < config_.joint_count(); ++i) {
        if (data_.position_windows_[i].expired(now)) {
            return position_error(s.joints, config_, i, "soft_timeout");
        }
    }
    return {};
}

void Motion::trip_safety_locked(const std::string& reason, std::int64_t now, bool driver_fault) {
    if (safety_.fault) return;
    safety_ = {true, driver_fault, now, reason, {}};
    safety_stop_seen_ = false;
    targets_enabled_ = false;
    target_ = {};
    handover_.reset();
    ++target_epoch_;
    command_barrier_mono_ns_ = now;
    const auto& motor = data_.state_.motor;
    protection_pending_ = motor_active(motor_mode(motor.mode));
    // The driver may reconnect before the product supervision loop reads the fault.
    if (driver_fault) {
        safety_.driver_detail = data_.state_.motor_status.message;
        if (safety_.driver_detail.empty()) safety_.driver_detail = reason;
        safety_.driver_detail += " driver_fault=" + std::to_string(motor.fault);
    }
    // Keep the fault-time evidence for Robot. A protective disable clears the live masks.
    // Driver timeouts use per-axis freshness. When the SDK trips first the last complete
    // batch can still have all feedback bits set, while individual replies have stopped.
    const bool stale = !driver_fault && reason == stale_feedback &&
                       !motor_feedback_fresh(motor, now, config_.feedback_timeout);
    const bool offline = driver_fault && motor_fault(motor.fault) == MotorFault::Offline;
    if (stale || offline) {
        const auto expected = open_bridge::motor_mask(motor.motor_count);
        auto missing = expected & ~motor.feedback_mask;
        if (stale && !missing && motor.online_mask) missing = expected & ~motor.online_mask;
        std::ostringstream detail;
        detail << (stale ? reason : safety_.driver_detail);
        if (missing && safety_.driver_detail.find("missing_slots=") == std::string::npos)
            detail << " missing_slots=0x" << std::hex << missing << std::dec;
        if ((stale || data_.state_.motor_status.message == "motor feedback timeout") &&
            motor.header.monotonic_ns > 0 && motor.header.monotonic_ns <= now) {
            detail << " feedback_age_ms=" << std::fixed << std::setprecision(1)
                   << age_ms(motor.header.monotonic_ns, now);
        }
        safety_.driver_detail = detail.str();
    }

    std::ostringstream out;
    out << "event=motion_safety_fault reason=" << reason << " feedback_check_ns=" << now
        << " driver_mode=" << motor.mode
        << " driver_fault=" << motor.fault << " driver_message=" << motor.message
        << " mapping_valid=" << data_.state_.mapping_valid
        << " feedback_valid=" << motor.feedback_valid
        << " feedback_age_ms=" << age_ms(motor.header.monotonic_ns, now)
        << " feedback_seq=" << motor.feedback_sequence << " online_mask=" << motor.online_mask
        << " feedback_mask=" << motor.feedback_mask << " last_publish_ns=" << last_publish_ns()
        << " control_publish_age_ms=" << age_ms(last_publish_ns(), now) << " motor_samples=[";
    for (std::size_t i = 0; i < motor.motor_count; ++i) {
        if (i) out << ';';
        out << "index=" << i << ",age_ms=" << age_ms(motor.sample_ns[i], now)
            << ",error=" << motor.errors[i];
    }
    out << "] action=revoke_targets_and_disable";
    logging::error("safety", out.str());
    data_.wakeup_.notify();
}

void Motion::clear_safety_locked(const char* recovery) {
    if (!safety_.fault) return;
    safety_ = {};
    safety_stop_seen_ = false;
    monitored_boot_ = 0;
    protection_pending_ = false;
    targets_enabled_ = false;
    target_ = {};
    handover_.reset();
    ++target_epoch_;
    command_barrier_mono_ns_ = monotonic_ns();
    logging::info("safety", std::string("event=motion_safety_cleared recovery=") + recovery +
                                " targets_enabled=0");
}

void Motion::check_safety_locked(std::int64_t now) {
    const auto& s = data_.state_;
    const auto& m = s.motor;
    const auto mode = motor_mode(m.mode);
    const auto fault = motor_fault(m.fault);
    const auto override_state = local_override(m.local_override);
    if (safety_.fault) {
        if (mode == MotorMode::Disabled || mode == MotorMode::PoweredOff ||
            mode == MotorMode::PreRun) {
            safety_stop_seen_ = true;
        }
        if (!protection_inflight_ && override_state != LocalOverride::None &&
            fault == MotorFault::None && !m.owner_session &&
            (mode == MotorMode::Disabled || mode == MotorMode::PoweredOff ||
             mode == MotorMode::PreRun)) {
            stream_enabled_ = false;
            managed_session_ = false;
            clear_safety_locked("local_stop_confirmed");
            return;
        }
        if (safety_.driver_fault && !protection_inflight_ &&
            (mode == MotorMode::Disabled || mode == MotorMode::PreRun) &&
            fault == MotorFault::None &&
            !m.owner_session && m.header.monotonic_ns > safety_.since_ns &&
            feedback_safety_error_locked(now).empty()) {
            clear_safety_locked("driver_recovered_disabled");
        }
        return;
    }
    if (mode == MotorMode::Fault || fault != MotorFault::None) {
        trip_safety_locked("driver reported fault", now, true);
        return;
    }
    if (stop_requested_) {
        monitored_boot_ = 0;
        return;
    }
    if (override_state != LocalOverride::None ||
        mode == MotorMode::Disabling ||
        mode == MotorMode::PoweringOff ||
        mode == MotorMode::PoweredOff) {
        monitored_boot_ = 0;
        targets_enabled_ = false;
        target_ = {};
        handover_.reset();
        return;
    }
    if (monitored_boot_ && (m.header.boot_id != monitored_boot_ || !motor_active(mode) ||
                            (m.owner_session && !owns(m)))) {
        trip_safety_locked("motor execution session ended unexpectedly", now);
        return;
    }
    if (!stream_enabled_ || !motor_active(mode) ||
        mode == MotorMode::Enabling || (m.owner_session && !owns(m))) {
        return;
    }
    monitored_boot_ = m.header.boot_id;
    if (auto error = feedback_safety_error_locked(now, true); !error.empty()) {
        trip_safety_locked(error, now);
    }
}

Reply Motion::prepare_enable() {
    std::unique_lock<std::mutex> lock(data_.mutex_);
    if (!data_.changed_.wait_for(lock, std::chrono::seconds(2), [&] {
            return stopping_ || data_.state_.motor_status.header.boot_id != 0;
        })) {
        return {false, "motor status unavailable for layout verification"};
    }
    if (stopping_) return {false, "sdk shutting down"};
    const auto boot_id = data_.state_.motor_status.header.boot_id;
    if (!layout_.matches(boot_id)) {
        lock.unlock();
        try {
            layout_.verify_driver(boot_id);
        } catch (const std::exception& error) {
            return {false, error.what()};
        }
        lock.lock();
    }
    const auto& status = data_.state_.motor_status;
    if (!layout_.matches(status.header.boot_id) || status.motor_count != config_.joint_count()) {
        return {false, "motor status does not match the configured layout"};
    }
    if (protection_inflight_ || protection_pending_) {
        return {false, "fault disable service is still pending"};
    }
    if (safety_.fault) {
        const auto& m = data_.state_.motor;
        const auto mode = motor_mode(m.mode);
        if ((mode != MotorMode::Disabled && mode != MotorMode::PreRun) ||
            motor_fault(m.fault) != MotorFault::None ||
            m.owner_session || data_.state_.power != PowerState::On) {
            return {false,
                    "fault recovery requires powered-on, disabled motors without a driver fault"};
        }
        clear_safety_locked("manual_enable");
    }
    return {true, "enable safety ready"};
}

Reply Motion::prepare_execution(bool reset) {
    std::lock_guard<std::mutex> lock(data_.mutex_);
    const auto now = monotonic_ns();
    const auto& m = data_.state_.motor;
    check_safety_locked(now);
    if (protection_inflight_ || protection_pending_) {
        return {false, "safety disable is pending"};
    }
    const auto mode = motor_mode(m.mode);
    if (stopping_ || !owns(m) || !motor_active(mode) ||
        mode == MotorMode::Enabling ||
        local_override(m.local_override) != LocalOverride::None ||
        motor_fault(m.fault) != MotorFault::None) {
        return {false, "execution requires enabled motors owned by this motion"};
    }
    const bool unloaded_reset = reset && mode == MotorMode::Enabled &&
                                !data_.control_start_ns_ && !safety_.fault;
    if (auto error = feedback_safety_error_locked(now, unloaded_reset); !error.empty()) return {false, error};
    if (safety_.fault) {
        if (!safety_stop_seen_) {
            return {false, "safety fault requires confirmed disable before recovery"};
        }
        clear_safety_locked("manual_execution_request");
    }
    return {true, "execution safety ready"};
}

void Motion::protect(const std::string& reason) {
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        const auto& m = data_.state_.motor;
        trip_safety_locked(reason, monotonic_ns(),
                           motor_mode(m.mode) == MotorMode::Fault ||
                               motor_fault(m.fault) != MotorFault::None);
    }
    process_protection();
}

void Motion::process_protection() {
    if (!protection_pending_ && !protection_inflight_) return;
    std::lock_guard<std::mutex> guard(protection_mutex_);
    if (protection_.valid() &&
        protection_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        const auto result = protection_.get();
        bool watchdog_fallback = false;
        {
            std::lock_guard<std::mutex> lock(data_.mutex_);
            if (result.success) {
                safety_stop_seen_ = true;
            } else if (safety_.fault && stream_enabled_) {
                stream_enabled_ = false;
                watchdog_fallback = true;
            }
        }
        protection_inflight_ = false;
        logging::write(result.success ? logging::Level::Info : logging::Level::Error, "safety",
                       "event=fault_disable_result success=" + std::to_string(result.success) +
                           " message=" + result.message);
        if (watchdog_fallback) {
            logging::error("safety",
                           "event=fault_disable_fallback action=stop_keepalive "
                           "awaiting=driver_watchdog_reset");
        }
    }
    if (protection_inflight_ || !protection_pending_.exchange(false)) return;
    {
        std::lock_guard<std::mutex> lock(data_.mutex_);
        if (!safety_.fault || !motor_active(motor_mode(data_.state_.motor.mode))) return;
        protection_inflight_ = true;
    }
    logging::info("safety", "event=fault_disable_requested transport=dds");
    protection_ = std::async(std::launch::async, [this] {
        try {
            return call_impl(DriverOp::Disable, 0, 0, 0, true);
        } catch (const std::exception& e) {
            return Reply{false, e.what()};
        }
    });
}

}  // namespace open_bridge::sdk::internal

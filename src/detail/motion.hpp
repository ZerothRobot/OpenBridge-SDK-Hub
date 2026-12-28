#pragma once
#include "open_bridge/internal/trajectory.hpp"
#include "detail/data.hpp"
#include "detail/joint_mapping.hpp"
#include "detail/motion_config.hpp"
#include "detail/target_interpolation.hpp"
#include <atomic>
#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace open_bridge::sdk::internal {

struct SafetyState {
    bool fault{false};
    bool driver_fault{false};
    std::int64_t since_ns{};
    std::string reason;
    std::string driver_detail;
};

struct Snapshot : Measurements {
    InternalJointTarget target{};
    SafetyState safety{};
    bool targets_enabled{false};
    std::string command_error;
};

struct TargetHandover {
    InternalJointTarget from;
    std::int64_t duration_ns;
    std::int64_t started_ns{};

    bool apply(InternalJointTarget& next, std::int64_t now);
};

// Layer-01 Safety + Layer-03 Motor Command Broker.
class Motion {
public:
    Motion(const MotionConfig& config, const comms::detail::RobotIo& node, MotorLayoutClient& layout);
    ~Motion();
    Motion(const Motion&) = delete;
    Motion& operator=(const Motion&) = delete;

    const MotionConfig& config() const noexcept { return config_; }
    Measurements measurements() const { return data_.snapshot(); }
    bool wait_feedback(Measurements& out, std::chrono::milliseconds timeout);
    Snapshot snapshot() const;
    DeviceStatus device_status(std::string* driver_detail = nullptr) const;

    Reply call(DriverOp op, std::uint32_t motor_index = 0, std::uint32_t address = 0,
               std::uint32_t value = 0);
    Reply set_target(InternalJointTarget target, std::uint64_t source, std::uint64_t sequence,
                     std::int64_t captured_mono_ns, std::int64_t data_deadline_ns = 0,
                     std::int64_t interpolation_ns = 0);
    // On success target contains the actual command selected before joint mapping.
    bool publish(InternalJointTarget& target);
    void heartbeat();

    Reply prepare_enable();
    Reply prepare_execution(bool reset = false);
    Reply start_targets();
    void stop_targets(const std::optional<TargetHandover>& next = std::nullopt);
    void cancel_source(std::uint64_t source);
    void protect(const std::string& reason);
    void process_protection();

    bool targets_enabled() const;
    std::uint64_t target_epoch() const;
    bool owns(const open_bridge::MotorState& motor) const noexcept {
        return motor.owner_session == session_;
    }
    std::optional<std::uint64_t> attach_enabled_session(bool adopt = false);
    bool wait_enabled_session(std::chrono::milliseconds timeout);
    void release();
    void stop();

    int wakeup_fd() const noexcept { return data_.wakeup_fd(); }
    bool consume_updates();
    void observe_joy(Data::JoyObserver observer) { data_.observe_joy(std::move(observer)); }
    void observe_status(Robot::StatusCallback callback);

    std::uint64_t published_commands() const noexcept {
        return published_commands_.load(std::memory_order_relaxed);
    }
    std::int64_t last_publish_ns() const noexcept {
        return last_publish_ns_.load(std::memory_order_relaxed);
    }

private:
    Reply call_impl(DriverOp op, std::uint32_t motor_index, std::uint32_t address,
                    std::uint32_t value, bool protective = false);
    std::string feedback_safety_error_locked(std::int64_t now, bool running = false);
    void check_safety_locked(std::int64_t now);
    void trip_safety_locked(const std::string& reason, std::int64_t now, bool driver_fault = false);
    void clear_safety_locked(const char* recovery);
    void publish_joint_feedback();

    MotionConfig config_;
    JointMapping mapping_;
    const std::uint64_t session_;
    MotorLayoutClient& layout_;
    Data data_;

    struct FeedbackReader {};
    struct FeedbackCursor { std::uint64_t boot, sequence; };
    std::map<std::weak_ptr<FeedbackReader>, FeedbackCursor, std::owner_less<>> feedback_readers_;

    comms::ServiceClient<comms::DDSServiceMotorMaintenance> maintenance_;
    comms::ServiceClient<DDSServiceStdTrigger> enable_;
    comms::ServiceClient<DDSServiceStdTrigger> disable_;
    comms::ServiceClient<DDSServiceStdSetBool> power_;
    comms::ChannelPublisher<DDSChannelJointState> joint_feedback_;
    comms::ChannelPublisher<DDSChannelJointState> joint_target_;
    comms::JointState joint_message_{};
    comms::JointState target_message_{};

    std::mutex output_mutex_;
    std::mutex protection_mutex_;
    std::future<Reply> protection_;
    std::atomic<bool> protection_pending_{false};
    std::atomic<bool> protection_inflight_{false};
    std::atomic<std::uint64_t> published_commands_{0};
    std::atomic<std::int64_t> last_publish_ns_{0};
    std::atomic<bool> publish_failed_{false};

    bool joint_failed_{false};
    bool target_failed_{false};
    bool target_rejected_{false};
    bool stopping_{false};
    bool stop_requested_{false};
    bool stream_enabled_{false};
    bool managed_session_{false};
    bool targets_enabled_{false};
    bool safety_stop_seen_{false};
    std::uint64_t lifecycle_generation_{0};
    std::uint64_t monitored_boot_{0};
    std::uint64_t feedback_boot_{0};
    std::uint64_t feedback_sequence_{0};
    std::uint64_t control_sequence_{0};
    std::uint64_t target_sequence_{0};
    std::uint64_t target_epoch_{0};
    std::uint64_t target_source_{0};
    std::int64_t command_barrier_mono_ns_{0};  // Strictly monotonic steady_clock!
    std::map<std::uint64_t, std::uint64_t> source_sequences_;
    InternalJointTarget target_{};
    std::optional<TargetInterpolator> interpolator_;
    std::optional<TargetHandover> handover_;
    SafetyState safety_{};
    std::string command_error_;
};

}  // namespace open_bridge::sdk::internal

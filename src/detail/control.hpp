#pragma once
#include "detail/motion.hpp"
#include "open_bridge/internal/pose_planner.hpp"
#include "open_bridge/sdk.hpp"
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <utility>

namespace open_bridge::sdk::internal {

// Layer-03 Execution Controller (zero Vexis::StateMachine dependency).
class Control {
public:
    enum class Mode { Idle, Manual, Hold, Reset };

    Control(const MotionConfig& config, Motion& motion);
    ~Control();

    bool arm(bool enabled);
    Reply start(bool require_imu = false);
    Reply begin_handover(std::chrono::milliseconds duration);
    Reply stop(StopMode mode = StopMode::Idle);
    using PoseTask = std::shared_ptr<std::promise<ActionResult>>;
    PoseTask move_to_async(const JointVector& position, bool reset = false,
                           std::shared_ptr<PosePlanner> path = {});
    void cancel(const PoseTask& task);

    bool targets_enabled() const;
    InternalJointTarget tick();
    std::pair<std::string, std::string> status() const;
    void shutdown();

private:
    bool ready(const Snapshot& s, bool require_imu, std::int64_t now) const;
    Reply start_locked(bool require_imu);
    Reply move_to_locked(const JointVector& position, bool reset, std::shared_ptr<PosePlanner> path);
    void begin_pose(const FixedAxisArray& start, const JointVector& goal, std::int64_t now);
    bool retreat(const JointFeedback& feedback, std::int64_t now);
    Reply stop_locked(StopMode mode);
    void idle_locked(const std::string& message);
    void finish_reset(bool success, const std::string& message);
    void issue_locked(const std::string& message);
    InternalJointTarget select_target_locked(const Snapshot& s, std::int64_t now);

    MotionConfig config_;
    Motion& broker_;
    mutable std::mutex mutex_;
    Mode mode_{Mode::Idle};
    bool armed_{false};
    bool targets_enabled_{false};
    bool requires_imu_{false};
    bool stopped_{false};
    bool control_issue_{false};
    std::uint64_t motor_boot_{0};
    std::int64_t started_ns_{0};
    double transition_duration_{3.0};
    FixedAxisArray transition_start_{};
    FixedAxisArray transition_target_{};
    InternalJointTarget target_{};
    InternalJointTarget last_sent_{};
    std::string message_{"idle"};
    std::shared_ptr<PosePlanner> path_;
    bool approaching_via_{};
    PoseTask reset_completion_;
};

}  // namespace open_bridge::sdk::internal

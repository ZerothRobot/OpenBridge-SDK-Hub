#pragma once
#include "detail/battery.hpp"
#include "detail/motion_config.hpp"
#include "detail/motion_runtime.hpp"
#include "open_bridge/sdk.hpp"
#include "open_bridge_comms/robot_node.hpp"
#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <vector>

namespace open_bridge::sdk {

struct Robot::Impl {
    Impl(const internal::MotionConfig& c, std::shared_ptr<comms::robot::Node> process_node);
    ~Impl();

    std::shared_ptr<comms::robot::Node> node;
    internal::MotorLayoutClient layout;
    internal::MotionConfig config;
    internal::BatteryMonitor battery;
    internal::MotionRuntime runtime;
    std::mutex lifecycle_mutex;
    std::mutex wait_mutex;
    std::condition_variable wait_cv;
    std::atomic<bool> closing{false};
    std::vector<std::shared_ptr<ModelHandle>> models;
    std::uint64_t source{};
    std::uint64_t sequence{0};
};

namespace internal {

struct RobotBridge {
    using ImplPtr = std::shared_ptr<Robot::Impl>;
    using ImplWeakPtr = std::weak_ptr<Robot::Impl>;

    static ImplPtr impl(Robot& robot) { return robot.impl_; }
    static std::unique_ptr<Robot> create(const MotionConfig& config, std::shared_ptr<comms::robot::Node> node) {
        return std::unique_ptr<Robot>(new Robot(std::make_shared<Robot::Impl>(config, std::move(node))));
    }
    static Feedback make_feedback(const Measurements& input, const MotionConfig& config,
                                  AnkleSpace space = AnkleSpace::Joint);
    static InternalJointTarget make_internal_target(const JointTarget& t, const MotionConfig& config,
                                                    AnkleSpace space = AnkleSpace::Joint);
    static InternalJointTarget make_internal_target(const MotorTarget& t, const MotionConfig& config);
    static void notify_waiters(Robot::Impl& impl);
    static void assert_outside_model_callback();
    static void* executing_model_ptr(void* set = nullptr, bool update = false);
};

}  // namespace internal
}  // namespace open_bridge::sdk

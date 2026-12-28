#pragma once
#include "detail/control.hpp"
#include "detail/events.hpp"
#include "detail/motion.hpp"
#include "detail/runtime.hpp"
#include <atomic>
#include <exception>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace open_bridge::sdk::internal {

// Owns the dedicated 500 Hz motion control loop thread.
class MotionRuntime {
public:
    MotionRuntime(const MotionConfig& config, const comms::detail::RobotIo& node,
                  MotorLayoutClient& layout);
    ~MotionRuntime();
    MotionRuntime(const MotionRuntime&) = delete;
    MotionRuntime& operator=(const MotionRuntime&) = delete;

    Motion& motion() noexcept { return motion_; }
    Control& control() noexcept { return control_; }
    std::uint64_t control_ticks() const noexcept { return control_ticks_.load(std::memory_order_relaxed); }
    void synchronize();
    void rethrow_if_failed() const;

private:
    void run();

    std::unique_ptr<ProcessLock> lock_;
    Motion motion_;
    Control control_;
    std::atomic<bool> stopping_{false};
    std::atomic<std::uint64_t> control_ticks_{0};
    Wakeup stop_wakeup_;
    std::mutex session_mutex_;
    bool armed_{false};
    std::uint64_t boot_{0};
    mutable std::mutex error_mutex_;
    std::exception_ptr failure_;
    std::thread thread_;
};

}  // namespace open_bridge::sdk::internal

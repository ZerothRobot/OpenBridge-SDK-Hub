#include "detail/motion_runtime.hpp"
#include <algorithm>

namespace open_bridge::sdk::internal {

MotionRuntime::MotionRuntime(const MotionConfig& config, const comms::detail::RobotIo& node,
                             MotorLayoutClient& layout)
    : lock_(config.enable_process_lock
                ? std::make_unique<ProcessLock>(config.transport == Transport::Shm ? "motion-shm"
                                                                                   : "deploy")
                : nullptr),
      motion_(config, node, layout),
      control_(config, motion_),
      thread_([this] {
          try {
              run();
          } catch (...) {
              std::lock_guard<std::mutex> lock(error_mutex_);
              failure_ = std::current_exception();
              stopping_ = true;
          }
          // Both loop failure and normal shutdown must release the session while DDS is live.
          try {
              control_.shutdown();
              motion_.release();
          } catch (...) {
              std::lock_guard<std::mutex> lock(error_mutex_);
              if (!failure_) failure_ = std::current_exception();
          }
          motion_.stop();
      }) {}

MotionRuntime::~MotionRuntime() {
    stopping_ = true;
    stop_wakeup_.notify();
    if (thread_.joinable()) thread_.join();
}

void MotionRuntime::synchronize() {
    std::lock_guard<std::mutex> lock(session_mutex_);
    const auto active_boot = motion_.attach_enabled_session();
    if (active_boot && (!armed_ || boot_ != *active_boot)) {
        armed_ = control_.arm(true);
        boot_ = *active_boot;
    } else if (!active_boot && armed_) {
        control_.arm(false);
        armed_ = false;
        boot_ = 0;
    }
}

void MotionRuntime::rethrow_if_failed() const {
    std::lock_guard<std::mutex> lock(error_mutex_);
    if (failure_) std::rethrow_exception(failure_);
}

void MotionRuntime::run() {
    if (motion_.config().pin_control_thread &&
        motion_.config().transport != Transport::DdsRemote) {
        bind_isolated_thread(1, "m3-control", 60);
    }
    constexpr double kMaxControlHz = 500.0;
    PeriodicTimer timer(std::min(motion_.config().control_hz, kMaxControlHz));
    PollSet poll({timer.fd(), motion_.wakeup_fd(), stop_wakeup_.fd()});
    while (!stopping_) {
        const auto& ready = poll.wait();
        if (stopping_) break;
        const bool tick_due = ready[0] && timer.consume();
        const bool woke = ready[1] && motion_.consume_updates();
        if (ready[2]) stop_wakeup_.consume();
        if (woke || tick_due) synchronize();
        if (tick_due) {
            control_ticks_.fetch_add(1, std::memory_order_relaxed);
            control_.tick();
        }
    }
}

}  // namespace open_bridge::sdk::internal

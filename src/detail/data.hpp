#pragma once
#include "detail/events.hpp"
#include "detail/joint_mapping.hpp"
#include "detail/motion_config.hpp"
#include "detail/motor_layout.hpp"
#include "detail/transport.hpp"
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace open_bridge::sdk::internal {

inline constexpr double kJoyTimeoutSeconds = 0.5;

struct Measurements {
    open_bridge::ImuState imu{};
    open_bridge::MotorState motor{};
    JointFeedback joints{};
    AnkleJacobians ankle_jacobians;
    JoyData joy{};
    comms::ImuDriverState imu_status{};
    comms::MotorDriverState motor_status{};
    comms::JoyDriverState joy_status{};
    PowerState power{PowerState::Unknown};
    bool mapping_valid{false};
};

// Layer-02 Data Cache: subscribes to SHM or DDS using the process node's endpoints,
// computes ankle FK outside mutex_, and dispatches callbacks outside locks.
class Data {
public:
    using JoyObserver = std::function<void(const JoyData&, bool initial)>;
    using StatusObserver = std::function<void()>;

    Data(const MotionConfig& config, const comms::detail::RobotIo& node,
         const JointMapping& mapping, const MotorLayoutClient& layout);
    ~Data();
    Data(const Data&) = delete;
    Data& operator=(const Data&) = delete;

    void close();
    void observe_joy(JoyObserver observer);
    void observe_status(StatusObserver observer);
    Measurements snapshot() const;
    int wakeup_fd() const noexcept { return wakeup_.fd(); }
    bool consume_updates() { return wakeup_.consume(); }

private:
    friend class Motion;
    void copy_locked(Measurements& out) const;
    bool accept_motor_locked(std::int64_t stamp) const;
    void notify_status_outside_lock();

    const JointMapping& mapping_;
    const MotorLayoutClient& layout_;

    mutable std::mutex mutex_;
    std::condition_variable changed_;
    Wakeup wakeup_;
    Measurements state_{};
    std::int64_t control_start_ns_{};
    PositionWindows position_windows_{};
    std::string position_error_;
    bool first_position_{true};
    std::string mapping_error_;
    std::uint64_t retired_motor_boot_{};
    std::int64_t boot_stamp_ns_{};
    Header first_motor_{}, first_imu_{};

    std::mutex observer_mutex_;
    JoyObserver joy_observer_;
    StatusObserver status_observer_;

    std::unique_ptr<MotionTransport> transport_;
    comms::ChannelSubscriber<comms::DDSChannelImuDriverState> imu_state_;
    comms::ChannelSubscriber<comms::DDSChannelMotorDriverState> driver_state_;
    comms::ChannelSubscriber<comms::DDSChannelJoyDriverState> joy_state_;
    comms::ChannelSubscriber<comms::DDSChannelJoyData> joy_data_;
};

}  // namespace open_bridge::sdk::internal

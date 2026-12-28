#pragma once
#include "open_bridge/sdk.hpp"
#include "open_bridge_comms/robot_node.hpp"
#include "open_bridge_comms/sensor_dds.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace open_bridge::sdk::internal {

// Keep variable-length battery data out of the motion loop and its locks.
class BatteryMonitor {
public:
    explicit BatteryMonitor(const comms::robot::Node& node)
        : subscription_(node.channels.subscriber.BatteryState(
              [this](const comms::BatteryState& state) { receive(state); })) {
        if (!subscription_.Ok()) throw std::runtime_error(subscription_.LastError());
    }

    std::optional<BatteryState> latest() {
        std::lock_guard lock(mutex_);
        if (subscription_.GetMatchedCount() <= 0) latest_.reset();
        if (!latest_ || Clock::now() - received_ >= kTimeout) return std::nullopt;
        return latest_;
    }

private:
    using Clock = std::chrono::steady_clock;
    static constexpr auto kTimeout = std::chrono::seconds(2);

    static bool valid(const comms::BatteryState& s) {
        namespace values = vexis::sensor_msgs::msg::BatteryState_Constants;
        const auto nonnegative = [](float v) { return std::isnan(v) || (v >= 0 && std::isfinite(v)); };
        // Mini3 reports up to sixteen cell slots.
        return s.cell_voltage.size() <= 16 && s.cell_temperature.size() <= 16 &&
               (s.present ? s.voltage > 0 && std::isfinite(s.voltage) : nonnegative(s.voltage)) &&
               !std::isinf(s.temperature) && !std::isinf(s.current) &&
               nonnegative(s.charge) && nonnegative(s.capacity) && nonnegative(s.design_capacity) &&
               (std::isnan(s.percentage) || (s.percentage >= 0 && s.percentage <= 1)) &&
               s.power_supply_status <= values::POWER_SUPPLY_STATUS_FULL &&
               s.power_supply_health <= values::POWER_SUPPLY_HEALTH_SAFETY_TIMER_EXPIRE &&
               s.power_supply_technology <= values::POWER_SUPPLY_TECHNOLOGY_LIMN &&
               std::all_of(s.cell_voltage.begin(), s.cell_voltage.end(), nonnegative) &&
               std::none_of(s.cell_temperature.begin(), s.cell_temperature.end(),
                            [](float v) { return std::isinf(v); });
    }

    void receive(const comms::BatteryState& s) {
        const auto stamp = comms::stamp_ns(s.header);
        std::lock_guard lock(mutex_);
        if (stamp <= 0 || s.header.stamp.nanosec >= 1'000'000'000 || !valid(s)) {
            latest_.reset();
            return;
        }
        // Remote hosts need not share a wall clock. Only a new sample refreshes the timeout.
        const auto now = Clock::now();
        if (latest_ && (stamp == latest_->stamp_ns ||
                        (stamp < latest_->stamp_ns && now - received_ < kTimeout))) return;
        latest_ = BatteryState{stamp, s.header.frame_id, s.voltage, s.temperature, s.current,
                               s.charge, s.capacity, s.design_capacity, s.percentage,
                               s.power_supply_status, s.power_supply_health, s.power_supply_technology,
                               s.present, s.cell_voltage, s.cell_temperature, s.location, s.serial_number};
        received_ = now;
    }

    std::mutex mutex_;
    std::optional<BatteryState> latest_;
    Clock::time_point received_{};
    comms::ChannelSubscriber<DDSChannelBatteryState> subscription_;
};

}  // namespace open_bridge::sdk::internal

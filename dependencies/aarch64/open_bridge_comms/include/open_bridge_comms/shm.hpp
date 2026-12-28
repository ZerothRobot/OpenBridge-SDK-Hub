#pragma once
#include "open_bridge_comms/communication.hpp"
#include "open_bridge_comms/messages.hpp"
#include "vexis/transport/shm/shm_channel.h"
#include <type_traits>

namespace open_bridge::comms {

// High-rate measurement payload only; status, faults, lifecycle and maintenance stay on DDS.
struct MotorSamples {
    Header header;
    std::uint32_t motor_count{}, reserved{};
    MotorVector position{}, velocity{}, effort{}, nominal_effort{};
    std::array<std::int64_t, kMaxMotors> sample_ns{};  // Unix system-clock sample times on wire
    std::uint64_t feedback_sequence{};
};

static_assert(std::is_trivially_copyable_v<open_bridge::ImuState> &&
              std::is_standard_layout_v<open_bridge::ImuState>);
static_assert(std::is_trivially_copyable_v<MotorSamples> &&
              std::is_standard_layout_v<MotorSamples>);
static_assert(std::is_trivially_copyable_v<open_bridge::MotorControl> &&
              std::is_standard_layout_v<open_bridge::MotorControl>);

DEFINE_SHM_RAW_STRUCT_CHANNEL(open_bridge::ImuState, SHMChannelImu)
DEFINE_SHM_RAW_STRUCT_CHANNEL(open_bridge::comms::MotorSamples, SHMChannelMotorSamples)
DEFINE_SHM_RAW_STRUCT_CHANNEL(open_bridge::MotorControl, SHMChannelMotorControl)

MotorSamples samples(const MotorState&);
bool apply_samples(const MotorSamples&, MotorState&);

}  // namespace open_bridge::comms

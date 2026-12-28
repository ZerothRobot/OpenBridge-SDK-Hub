#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

namespace open_bridge {

// Hardware controller capacity: M3RT supports up to 6 motors x 4 CAN channels.
inline constexpr std::size_t kMaxMotors = 24;
inline constexpr std::uint32_t kVersion = 10;

inline constexpr std::uint32_t motor_mask(std::size_t count) {
    return count > 0 && count <= kMaxMotors ? (1u << count) - 1u : 0u;
}

using MotorVector = std::array<double, kMaxMotors>;

struct Header {
    std::uint32_t version{kVersion};
    std::uint32_t reserved{};
    std::uint64_t sequence{};
    std::int64_t stamp_ns{};      // Unix system-clock publication time on all transports
    std::int64_t monotonic_ns{};  // Receiver-local steady clock; never compare across hosts
    std::uint64_t boot_id{};
};

struct ImuState {
    Header header;
    std::array<double, 4> orientation{};          // w, x, y, z; body -> world
    std::array<double, 3> angular_velocity{};     // rad/s, body frame
    std::array<double, 3> linear_acceleration{};  // m/s^2, body frame
    double temperature{};
};

struct MotorState {
    Header header;  // Complete batch metadata; sample_ns holds per-motor local steady sample times
    std::uint64_t owner_session{};
    std::uint32_t mode{};
    std::uint32_t online_mask{};    // Driver-reported real-time online bitmask
    std::uint32_t feedback_mask{};  // Driver-reported fresh feedback bitmask
    std::uint32_t fault{};
    std::uint32_t local_override{};
    std::uint32_t motor_count{};
    MotorVector position{}, velocity{}, effort{};
    MotorVector nominal_effort{};
    std::array<std::int64_t, kMaxMotors> sample_ns{};
    std::array<std::uint32_t, kMaxMotors> errors{};
    std::uint32_t feedback_valid{};
    char message[128]{};
    std::uint64_t feedback_sequence{};
};

struct MotorControl {
    Header header;
    std::uint64_t target_boot_id{};
    std::uint64_t session{};
    std::uint64_t target_sequence{};
    // Steady-clock deadline locally; converted explicitly to Unix time on wire via command_to_system_time().
    std::int64_t valid_until_ns{};
    std::uint32_t has_target{};
    std::uint32_t motor_count{};
    std::uint32_t mode{};
    std::uint32_t reserved{};
    MotorVector position{}, velocity{}, effort{}, kp{}, kd{};
};

}  // namespace open_bridge

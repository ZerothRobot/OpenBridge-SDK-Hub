#pragma once
#include "open_bridge/sdk.hpp"
#include <cstdint>

namespace open_bridge::sdk::internal {

enum class MaintenanceOp : std::uint32_t {
    Begin = 1,
    EnterEeprom,
    Read,
    Write,
    Reset,
    End,
    ResetAll,
    ReadParameter,
    WriteParameter,
    ResetDevice
};

enum class MaintenanceStatus : std::uint32_t { Ok, Failed, Busy, Unknown };

inline constexpr std::uint32_t to_wire(MotorMode mode) noexcept {
    return static_cast<std::uint32_t>(mode);
}

inline constexpr std::uint32_t to_wire(MotorFault fault) noexcept {
    return static_cast<std::uint32_t>(fault);
}

inline constexpr std::uint32_t to_wire(LocalOverride value) noexcept {
    return static_cast<std::uint32_t>(value);
}

inline constexpr std::uint32_t to_wire(MaintenanceOp op) noexcept {
    return static_cast<std::uint32_t>(op);
}

inline constexpr std::uint32_t to_wire(MaintenanceStatus status) noexcept {
    return static_cast<std::uint32_t>(status);
}

inline constexpr MotorMode motor_mode(std::uint32_t raw) noexcept {
    return static_cast<MotorMode>(raw);
}

inline constexpr MotorFault motor_fault(std::uint32_t raw) noexcept {
    return static_cast<MotorFault>(raw);
}

inline constexpr LocalOverride local_override(std::uint32_t raw) noexcept {
    return static_cast<LocalOverride>(raw);
}

inline constexpr bool valid_command_mode(std::uint32_t raw) noexcept {
    return raw <= to_wire(MotorMode::Disabling);
}

inline constexpr bool valid_status_mode(std::uint32_t raw) noexcept {
    return raw <= to_wire(MotorMode::Disabling) || raw == to_wire(MotorMode::PreRun);
}

inline constexpr bool valid_fault(std::uint32_t raw) noexcept {
    return raw <= to_wire(MotorFault::InvalidCommand);
}

inline constexpr bool valid_local_override(std::uint32_t raw) noexcept {
    return raw <= to_wire(LocalOverride::PowerOff);
}

}  // namespace open_bridge::sdk::internal

#pragma once
#include "open_bridge_comms/messages.hpp"
#include <string>

namespace open_bridge {

std::int64_t monotonic_ns();
std::uint64_t new_id();
Header header(std::uint64_t boot, std::uint64_t sequence);

// Project a synchronized Unix system timestamp onto the receiver's steady clock.
// Up to 5 ms ahead is accepted as clock skew; larger future times return 0.
std::int64_t local_sample_time(std::int64_t system_stamp, const Header& received,
                               bool arrival_clock = false);

// Explicit wire <-> local deadline conversion helpers.
MotorControl command_to_system_time(MotorControl command);
bool receive_command_time(MotorControl& command, bool arrival_clock,
                          const Header& received, double lifetime_seconds);

bool fresh(std::int64_t stamp, std::int64_t now, double timeout);
void text_message(char (&out)[128], const std::string& text);

}  // namespace open_bridge

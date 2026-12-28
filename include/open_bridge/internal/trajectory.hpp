#pragma once

namespace open_bridge::sdk::internal {

// Normalized time in [0, 1], zero velocity and acceleration at both ends.
inline double quintic_blend(double u) {
    return u * u * u * (10.0 + u * (-15.0 + 6.0 * u));
}

inline double quintic_rate(double u, double duration) {
    return 30.0 * u * u * (1.0 - u) * (1.0 - u) / duration;
}

// Peak normalized speed is 1.875, with headroom for sampling.
inline double minimum_duration(double distance, double velocity_limit) {
    return 1.95 * distance / velocity_limit;
}

}  // namespace open_bridge::sdk::internal

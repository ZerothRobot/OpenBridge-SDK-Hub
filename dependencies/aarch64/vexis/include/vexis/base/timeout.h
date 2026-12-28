#ifndef VEXIS_BASE_TIMEOUT_H_
#define VEXIS_BASE_TIMEOUT_H_

#include <chrono>

namespace Vexis {

using Timeout = std::chrono::milliseconds;

inline constexpr Timeout kDefaultServiceTimeout{5000};
inline constexpr Timeout kInfiniteTimeout = Timeout::max();

inline constexpr bool IsInfiniteTimeout(Timeout timeout) noexcept {
  return timeout == kInfiniteTimeout;
}

}  // namespace Vexis

#endif  // VEXIS_BASE_TIMEOUT_H_

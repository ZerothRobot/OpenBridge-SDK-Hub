#ifndef VEXIS_BASE_TIME_TYPES_H_
#define VEXIS_BASE_TIME_TYPES_H_

#include <stdint.h>
#include <time.h>

namespace Common {
struct Time {
  int32_t sec_{0};
  uint32_t nsec_{0};

  // 1. 转换为总纳秒 (必须用 int64_t 防止溢出)
  int64_t ToNsec() const {
    return static_cast<int64_t>(sec_) * 1000000000LL + nsec_;
  }

  // 2. 转换为总秒数 (浮点数)
  double ToSec() const {
    return static_cast<double>(sec_) + static_cast<double>(nsec_) * 1e-9;
  }

  // 3. 核心：重载减法运算符
  Time operator-(const Time& other) const {
    // 先全部转成 int64_t 纳秒进行安全的减法运算
    int64_t diff_nsec = this->ToNsec() - other.ToNsec();

    Time result;
    // 算出整数秒部分
    result.sec_ = static_cast<int32_t>(diff_nsec / 1000000000LL);
    // 算出纳秒余数部分
    int64_t rem_nsec = diff_nsec % 1000000000LL;

    // 【关键】修正负数余数！
    // C++ 中负数取余结果仍是负数，但我们的 nsec_ 是无符号的 uint32_t
    // 必须向 sec_ 借 1 秒，来保证 nsec_ 始终为正
    if (rem_nsec < 0) {
      result.sec_ -= 1;
      rem_nsec += 1000000000LL;
    }

    result.nsec_ = static_cast<uint32_t>(rem_nsec);
    return result;
  }
};
}  // namespace Common

inline constexpr int kTimestampFramesMax = 5;

namespace Vexis {
using Time = Common::Time;

namespace detail {

inline int64_t RealtimeNowNsec() noexcept {
  timespec ts{};
  clock_gettime(CLOCK_REALTIME, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

inline int64_t MonotonicNowNsec() noexcept {
  timespec ts{};
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

inline Common::Time TimeFromNsec(int64_t nsec) noexcept {
  if (nsec <= 0) return {};
  return {static_cast<int32_t>(nsec / 1000000000LL),
          static_cast<uint32_t>(nsec % 1000000000LL)};
}

}  // namespace detail
}  // namespace Vexis

namespace Frame::Common {
enum ClockMode {
  kRealTime = 0,
  kSteadyTime,
  kSimTime
};
}  // namespace Frame::Common

#endif  // VEXIS_BASE_TIME_TYPES_H_

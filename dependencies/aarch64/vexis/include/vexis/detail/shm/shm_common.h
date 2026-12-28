#ifndef VEXIS_DETAIL_SHM_SHM_COMMON_H_
#define VEXIS_DETAIL_SHM_SHM_COMMON_H_

#include <pthread.h>
#ifdef __linux__
#include <linux/futex.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#include <atomic>
#include <climits>
#include <cstdint>
#include <string>

namespace Vexis {

constexpr uint32_t kShmMaxProcesses = 64;
constexpr size_t kShmCacheLine = 64;
constexpr int64_t kShmHeartbeatIntervalNsec = 100 * 1000 * 1000LL;
constexpr int64_t kShmReclaimCheckIntervalNsec = 100 * 1000 * 1000LL;

inline uint32_t ShmLoadMagic(const uint32_t* magic) {
  return __atomic_load_n(magic, __ATOMIC_ACQUIRE);
}

inline void ShmStoreMagic(uint32_t* magic, uint32_t value) {
  __atomic_store_n(magic, value, __ATOMIC_RELEASE);
}

#ifdef __linux__
inline void ShmFutexWakeAll(std::atomic<uint32_t>* value) {
  syscall(SYS_futex, reinterpret_cast<uint32_t*>(value), FUTEX_WAKE, INT_MAX,
          nullptr, nullptr, 0);
}
#endif

size_t ShmAlignUp(size_t value, size_t alignment);
std::string ShmNormalizeName(const std::string& name);
int64_t ShmMonotonicNowNsec();
bool ShmIsProcessAlive(int32_t pid);
uint64_t ShmProcessStartTime(int32_t pid);
bool ShmIsProcessInstanceAlive(int32_t pid, uint64_t start_time);
bool ShmInitRobustMutex(pthread_mutex_t* mutex);
bool ShmLockRobustMutex(pthread_mutex_t* mutex);
void ShmSubtractAtomicSaturating(std::atomic<uint32_t>& value,
                                 uint32_t decrement);

}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_COMMON_H_

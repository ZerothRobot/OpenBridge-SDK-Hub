#ifndef VEXIS_CHANNEL_SHM_TYPES_H_
#define VEXIS_CHANNEL_SHM_TYPES_H_

#include <cstdint>

namespace Vexis {

enum class SHMOverflowPolicy {
  kDropNew = 0,
  kBlockProducer = 1,
};

struct SHMRingStats {
  uint64_t write_count{0};
  uint64_t overwrite_count{0};
  uint64_t drop_count{0};
  uint64_t blocked_write_count{0};
  uint64_t wait_timeout_count{0};
  uint64_t abandoned_write_count{0};
  uint64_t borrow_limit_drop_count{0};
  uint32_t subscriber_count{0};
  uint32_t lagging_subscriber_count{0};
  uint64_t oldest_subscriber_sequence{0};
};

struct SHMSubscriberInfo {
  int32_t pid{0};
  uint64_t generation{0};
  uint64_t cursor{0};
  uint64_t lag{0};
  int64_t last_heartbeat_nsec{0};
  bool alive{false};
};

struct SHMSlotInfo {
  uint64_t sequence{0};
  uint64_t generation{0};
  uint64_t payload_size{0};
  uint64_t type_hash{0};
  uint32_t type_alignment{0};
  uint32_t max_borrowed_samples_per_process{0};
  int64_t commit_nsec{0};
  int32_t writer_pid{0};
  uint32_t ref_count{0};
  bool writing{false};
};

}  // namespace Vexis

#endif  // VEXIS_CHANNEL_SHM_TYPES_H_

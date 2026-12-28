#ifndef VEXIS_DETAIL_SHM_SHM_RING_H_
#define VEXIS_DETAIL_SHM_SHM_RING_H_

#include "vexis/transport/shm/shm_types.h"
#include "vexis/detail/shm/shm_common.h"

#include <atomic>
#include <cstdint>
#include <cstddef>
#include <string>
#include <thread>
#include <vector>
#include <sys/types.h>

namespace Vexis {

class ShmRingBuffer;

struct ShmRingOptions {
  std::string name;
  size_t payload_size{0};
  uint64_t type_hash{0};
  uint32_t type_alignment{0};
  uint32_t capacity{64};
  mode_t mode{0666};
  uint32_t write_wait_timeout_us{1000};
  uint32_t max_borrowed_samples_per_process{0};
  bool pretouch_mapping{true};
  // Internal endpoint policy. Subscribers attach only to rings advertised by
  // the topic registry and must never recreate a publisher ring after the
  // publisher has gone away.
  bool create_if_missing{true};
};

struct ShmRingLoan {
  const void* data{nullptr};
  uint32_t slot_index{0};
  uint64_t sequence{0};
  uint64_t generation{0};
};

class ShmRingLoanGuard {
public:
  ShmRingLoanGuard(const ShmRingBuffer* ring, const ShmRingLoan& loan);
  ~ShmRingLoanGuard();

  ShmRingLoanGuard(const ShmRingLoanGuard&) = delete;
  ShmRingLoanGuard& operator=(const ShmRingLoanGuard&) = delete;

  const ShmRingLoan& Loan() const { return loan_; }
  void Reset();

private:
  const ShmRingBuffer* ring_{nullptr};
  ShmRingLoan loan_;
};

class ShmRingBuffer {
public:
  ShmRingBuffer() = default;
  ~ShmRingBuffer();

  ShmRingBuffer(const ShmRingBuffer&) = delete;
  ShmRingBuffer& operator=(const ShmRingBuffer&) = delete;

  bool OpenOrCreate(const ShmRingOptions& options);
  void Close();

  bool Write(const void* data, size_t size, uint64_t* sequence = nullptr);
  bool BeginWrite(void** data, uint64_t* sequence, uint32_t* slot_index);
  void CommitWrite(uint64_t sequence, uint32_t slot_index);
  void AbortWrite(uint64_t sequence, uint32_t slot_index);
  // ShmSubscriber owns one receiver lane and releases each sample before
  // advancing. It therefore cannot exceed the per-process borrow limit and
  // may avoid two shared atomic RMWs per delivered frame.
  bool TryAcquireForSubscriber(uint64_t sequence, ShmRingLoan* loan) const;
  void Release(const ShmRingLoan& loan) const;
  const std::atomic<uint32_t>* NotificationCounter() const;
  void AddNotificationWaiter() const;
  void RemoveNotificationWaiter() const;
  void NotifyAll() const;

  uint64_t LatestSequence() const;
  uint32_t Capacity() const noexcept { return cached_capacity_; }
  uint32_t SubscriberCount() const;
  SHMRingStats Stats() const;
  std::vector<SHMSubscriberInfo> SubscriberInfos() const;
  std::vector<SHMSlotInfo> SlotInfos() const;
  void SetOverflowPolicy(SHMOverflowPolicy policy);
  SHMOverflowPolicy OverflowPolicy() const;

  void AddSubscriber();
  void RemoveSubscriber();
  uint64_t SubscriberStartSequence() const;
  void UpdateSubscriberCursor(uint64_t next_sequence) const;
  uint64_t OldestSubscriberCursor(uint32_t* lagging_count = nullptr) const;

  static std::string MakeName(const std::string& topic);
  static bool NotifyName(const std::string& name);
  static bool UnlinkName(const std::string& name);

private:
  friend class ShmHeartbeatService;
  struct Header;
  struct ProcessSlot;
  struct SlotHeader;

  static size_t SlotStride(size_t payload_size);
  static size_t TotalSize(size_t payload_size, uint32_t capacity);
  static void ResetProcessSlot(ProcessSlot* process,
                               std::memory_order active_order);

  ProcessSlot* ProcessAt(uint32_t index) const;
  SlotHeader* SlotAt(uint32_t index) const;
  uint32_t SlotIndex(uint64_t sequence) const;
  void* PayloadAt(SlotHeader* slot) const;
  bool InitializeNewRegion(const ShmRingOptions& options);
  bool RegisterProcess();
  void UnregisterProcess();
  void RefreshHeartbeat() const;
  void ReclaimDeadProcesses(bool force = false);
  void ReclaimProcessSlot(uint32_t process_index);
  bool HasLiveProcesses() const;
  bool IsProcessSlotActive(const ProcessSlot* process) const;
  bool IsProcessSlotAlive(const ProcessSlot* process) const;
  bool IsSubscriberProcessAlive(const ProcessSlot* process) const;
  bool ReclaimDeadSlotOwners(SlotHeader* slot) const;
  bool WaitForSlotReadable(SlotHeader* slot);
  void ReclaimAbandonedWrite(SlotHeader* slot);
  void PretouchMapping() const;

  int fd_{-1};
  void* mapping_{nullptr};
  size_t mapping_size_{0};
  Header* header_{nullptr};
  uint8_t* process_base_{nullptr};
  uint8_t* slots_base_{nullptr};
  size_t cached_slot_stride_{0};
  uint32_t cached_capacity_{0};
  bool capacity_is_power_of_two_{false};
  std::string name_;
  bool subscriber_registered_{false};
  bool process_registered_{false};
  uint32_t process_index_{0};
  int32_t process_pid_{0};
  SHMOverflowPolicy overflow_policy_{SHMOverflowPolicy::kDropNew};
  uint32_t write_wait_timeout_us_{1000};
};

inline ShmRingLoanGuard::ShmRingLoanGuard(const ShmRingBuffer* ring,
                                          const ShmRingLoan& loan)
    : ring_(ring), loan_(loan) {}

inline ShmRingLoanGuard::~ShmRingLoanGuard() {
  Reset();
}

inline void ShmRingLoanGuard::Reset() {
  if (ring_ && loan_.data) {
    ring_->Release(loan_);
  }
  ring_ = nullptr;
  loan_ = {};
}

}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_RING_H_

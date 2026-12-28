#ifndef VEXIS_DETAIL_SHM_SHM_TOPIC_REGISTRY_H_
#define VEXIS_DETAIL_SHM_SHM_TOPIC_REGISTRY_H_

#include <atomic>
#include <climits>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <sys/types.h>

namespace Vexis {
namespace detail {

constexpr uint32_t kShmMaxPublishersPerTopic = 32;

struct ShmTopicOptions {
  std::string topic;
  size_t payload_size{0};
  uint64_t type_hash{0};
  uint32_t type_alignment{0};
  uint32_t capacity{0};
  mode_t mode{0666};
};

// Internal endpoint identity. It is deliberately not part of SHMChannel's
// callback or diagnostics API; applications continue to receive MsgType only.
struct ShmPublisherDescriptor {
  uint32_t slot{0};
  uint64_t generation{0};
  int32_t pid{0};
  uint64_t process_start_time{0};
  uint64_t subscriber_generation_watermark{0};
  std::string ring_name;
};

class ShmTopicRegistry {
public:
  ShmTopicRegistry() = default;
  ~ShmTopicRegistry();

  ShmTopicRegistry(const ShmTopicRegistry&) = delete;
  ShmTopicRegistry& operator=(const ShmTopicRegistry&) = delete;

  bool OpenOrCreate(const ShmTopicOptions& options);
  void Close();

  bool ReservePublisher(ShmPublisherDescriptor* descriptor);
  bool ActivatePublisher(const ShmPublisherDescriptor& descriptor);
  void ReleasePublisher(const ShmPublisherDescriptor& descriptor);
  std::vector<ShmPublisherDescriptor> Publishers(bool reclaim = true);
  void Maintain();
  uint64_t RegisterSubscriber();

  uint32_t TopologyValue() const;
  const std::atomic<uint32_t>* DataCounter() const;
  void AddDataWaiter() const;
  void RemoveDataWaiter() const;
  void NotifyData() const;
  void NotifyTopology() const;

  static std::string MakeName(const std::string& topic);
  static bool UnlinkTopic(const std::string& topic);

private:
  struct Header;
  struct PublisherSlot;

  PublisherSlot* SlotAt(uint32_t index) const;
  void ReclaimDeadPublishers(bool force = false);
  bool DescriptorMatches(const PublisherSlot* slot,
                         const ShmPublisherDescriptor& descriptor) const;

  int fd_{-1};
  void* mapping_{nullptr};
  size_t mapping_size_{0};
  Header* header_{nullptr};
  std::string name_;
  bool maintenance_registered_{false};
};

void ShmRegisterTopicMaintenance(ShmTopicRegistry* registry);
void ShmUnregisterTopicMaintenance(ShmTopicRegistry* registry);

class ShmPublisherRegistration {
public:
  ~ShmPublisherRegistration();

  ShmPublisherRegistration(const ShmPublisherRegistration&) = delete;
  ShmPublisherRegistration& operator=(const ShmPublisherRegistration&) = delete;

  static std::shared_ptr<ShmPublisherRegistration> Create(
      const ShmTopicOptions& options);

  const std::string& RingName() const;
  bool Activate();
  void NotifyData() const;

private:
  ShmPublisherRegistration() = default;

  std::shared_ptr<ShmTopicRegistry> registry_;
  ShmPublisherDescriptor descriptor_;
  bool reserved_{false};
  bool active_{false};
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_SHM_SHM_TOPIC_REGISTRY_H_

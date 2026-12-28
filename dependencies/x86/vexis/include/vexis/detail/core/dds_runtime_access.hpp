#ifndef VEXIS_DETAIL_CORE_DDS_RUNTIME_ACCESS_HPP_
#define VEXIS_DETAIL_CORE_DDS_RUNTIME_ACCESS_HPP_

#include "vexis/transport/dds/dds_manager.h"

namespace Vexis {
namespace detail {

class DDSRuntimeAccess {
 public:
  static eprosima::fastdds::dds::DomainParticipant* AcquireParticipant(
      int32_t style) {
    return DDSManager::AcquireParticipant(style);
  }

  static void ReleaseParticipant(int32_t style) {
    DDSManager::ReleaseParticipant(style);
  }

  static PthreadPool* CallbackExecutor() {
    return DDSManager::s_enable_pool_ ? DDSManager::s_pool_ : nullptr;
  }

  static bool HasParticipants() {
    std::lock_guard<std::mutex> lock(DDSManager::s_lifecycle_mutex_);
    for (auto* participant : DDSManager::s_participants_) {
      if (participant) return true;
    }
    return false;
  }

  static bool HasZones(int zones, const std::vector<std::string>& lan) {
    std::lock_guard<std::mutex> lock(DDSManager::s_lifecycle_mutex_);
    for (uint32_t i = 0; i < DDSManager::s_participants_.size(); ++i) {
      if (DDSManager::ZoneContainsScope(zones, i) &&
          (!DDSManager::s_participants_[i] || DDSManager::s_delete_requested_[i])) return false;
    }
    return lan.empty() || !(zones & ChannelManager::Common::kLanComms) ||
           DDSManager::s_lan_interfaces_ == lan;
  }

  static bool EnsureZone(int zone,
                         const std::vector<std::string>& node_interfaces = {},
                         bool* created_zone = nullptr) {
    return DDSManager::EnsureZone(zone, node_interfaces, created_zone);
  }
  static std::string Extend(const DDSManagerOptions& options) {
    return DDSManager::Extend(options);
  }
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_CORE_DDS_RUNTIME_ACCESS_HPP_

#ifndef DDS_MANAGER_H_
#define DDS_MANAGER_H_

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "vexis/base/channel_config.h"
#include "vexis/base/channel_types.h"
#include "vexis/base/time_types.h"

namespace eprosima::fastdds::dds {
class DomainParticipant;
class DomainParticipantQos;
}

namespace Vexis {
class PthreadPool;
namespace detail {
class DDSRuntimeAccess;
}
}

enum class DDSZone : uint32_t {
  kLocal = ChannelManager::Common::Zone::kLocalComms,
  kLan = ChannelManager::Common::Zone::kLanComms,
  kInternetServer = ChannelManager::Common::Zone::kInternetServerComms,
  kInternetClient = ChannelManager::Common::Zone::kInternetClientComms,
  kTransport = ChannelManager::Common::Zone::kTransportComms,
  kNode = ChannelManager::Common::Zone::kNodeComms,
  kZeroCopy = ChannelManager::Common::Zone::kZeroCopyComms,
};

constexpr DDSZone operator|(DDSZone lhs, DDSZone rhs) noexcept {
  return static_cast<DDSZone>(
      static_cast<uint32_t>(lhs) | static_cast<uint32_t>(rhs));
}

struct DDSDiscoveryOptions {
  std::string server_ip{"0.0.0.0"};
  uint16_t server_port{11811};
  // Kept for existing options initializers. Fast DDS v3 uses only the locator.
  std::string guid_prefix{"44.53.00.5f.45.50.52.4f.53.49.4d.41"};
};

struct DDSLanOptions {
  std::vector<std::string> interfaces;
};

struct DDSInternetOptions {
  std::vector<std::string> interfaces;
  std::string server_ip;
  uint16_t server_port{10250};
};

struct DDSNodeOptions {
  // Local interfaces allowed for kNode UDP, in addition to automatic "lo".
  std::vector<std::string> interfaces;
};

struct DDSManagerOptions {
  DDSZone zones{DDSZone::kTransport};
  bool enable_pool{false};
  std::optional<DDSDiscoveryOptions> discovery;
  std::optional<DDSLanOptions> lan;
  std::optional<DDSInternetOptions> internet;
  std::optional<DDSNodeOptions> node;
};

class DDSManager {
public:
  static bool Init(std::string app_id,
                   std::string node_name,
                   const DDSManagerOptions& options = {});
  static std::set<std::string> GetParticipants();
  static struct Common::Time Now(bool is_steady=false);
  static void Shutdown();
  static void ShutdownZone(DDSZone zone);
  static bool Ok();
  static std::string LastError();
private:
  // A publisher/subscriber owns the entities below a participant, while the
  // manager owns only the participant itself. A lease prevents Shutdown() from
  // reclaiming the participant before all child entities are gone.
  static eprosima::fastdds::dds::DomainParticipant* AcquireParticipant(
      int32_t style);
  static void ReleaseParticipant(int32_t style);

  static std::array<eprosima::fastdds::dds::DomainParticipant*, 6>
      s_participants_;
  static Vexis::PthreadPool* s_pool_;
  static bool s_enable_pool_;
  static bool s_pool_acquired_;
  static bool s_enable_discovery_;
  static std::vector<std::string> s_lan_interfaces_;
  static std::vector<std::string> s_internet_interfaces_;
  static std::vector<std::string> s_node_interfaces_;
  static std::string s_internet_server_ip_;
  static uint16_t s_internet_server_port_;
  static eprosima::fastdds::dds::DomainParticipant* CreateParticipantWithConfig(
      int domain_id,
      const eprosima::fastdds::dds::DomainParticipantQos& base_qos,
      uint32_t transport_mask,
      uint32_t shm_size,
      const std::vector<std::string>& network_interfaces,
      DDSScope scope);
  // Utilities such as TF, Clock, NodeCtl and NodeManager need a DDS participant
  // without overwriting the application's identity, zone selection or pool mode.
  static bool EnsureZone(int zone,
                         const std::vector<std::string>& node_interfaces = {},
                         bool* created_zone = nullptr);
  static std::string Extend(const DDSManagerOptions& options);
  static void InitParticipantLocked();
  static bool ZoneContainsScope(int zone, uint32_t scope);
  static void DeleteParticipantLocked(uint32_t scope);
  static void RequestDeleteZoneLocked(int zone);
  static bool PreparePoolReleaseLocked();

  static std::mutex s_lifecycle_mutex_;
  static std::array<uint32_t, 6> s_participant_users_;
  static std::array<bool, 6> s_delete_requested_;
  static bool s_shutdown_requested_;
  static bool s_init_ok_;
  static std::string s_last_error_;
  static std::string s_app_id_;
  static std::string s_node_name_;
  static int s_zone_;
  static std::vector<uint8_t> s_ip_;
  static uint16_t s_port_;
  friend class Vexis::detail::DDSRuntimeAccess;
  class PartListener;
  static PartListener s_listener_;
};


namespace Vexis {
using ::DDSZone;
using ::DDSDiscoveryOptions;
using ::DDSLanOptions;
using ::DDSInternetOptions;
using ::DDSNodeOptions;
using ::DDSManagerOptions;
using ::DDSManager;
}  // namespace Vexis

#endif

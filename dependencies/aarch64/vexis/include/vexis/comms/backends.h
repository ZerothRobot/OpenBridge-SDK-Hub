#pragma once
#include "vexis/comms/runtime.h"
#include <utility>
#include <tuple>
#include <algorithm>
#include <stdexcept>
#if defined(VEXIS_COMPONENT_DDS)
#include "vexis/transport/dds/dds_manager.h"
#include "vexis/detail/core/dds_runtime_access.hpp"
#endif
#if defined(VEXIS_COMPONENT_SHM)
#include "vexis/transport/shm/shm_manager.h"
#endif
#if defined(VEXIS_COMPONENT_ZENOH)
#include "vexis/transport/zenoh/zenoh_manager.h"
#endif
#if defined(VEXIS_COMPONENT_LCM)
#include "vexis/transport/lcm/lcm_manager.h"
#endif
namespace Vexis::Comms {
namespace internal {
#if defined(VEXIS_COMPONENT_SHM)
inline bool Same(const SHMManagerOptions& a, const SHMManagerOptions& b) {
  return a.enable_pool == b.enable_pool;
}
#endif
#if defined(VEXIS_COMPONENT_LCM)
inline bool Same(const LCMManagerOptions& a, const LCMManagerOptions& b) {
  return std::tie(a.enable_pool, a.url) == std::tie(b.enable_pool, b.url);
}
#endif
#if defined(VEXIS_COMPONENT_ZENOH)
inline bool SameInterfaces(const std::vector<ZenohInterfaceOptions>& a,
                           const std::vector<ZenohInterfaceOptions>& b) {
  return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](const auto& x, const auto& y) {
    return std::tie(x.name, x.address) == std::tie(y.name, y.address);
  });
}
inline bool Same(const ZenohManagerOptions& a, const ZenohManagerOptions& b) {
  if (a.enable_pool != b.enable_pool || !SameInterfaces(a.isolated.interfaces, b.isolated.interfaces) ||
      a.isolated.serial_endpoints != b.isolated.serial_endpoints || bool(a.external) != bool(b.external)) return false;
  if (!a.external) return true;
  const auto& x = *a.external; const auto& y = *b.external;
  return std::tie(x.fleet_id, x.robot_id, x.endpoints, x.gateway_topics) ==
         std::tie(y.fleet_id, y.robot_id, y.endpoints, y.gateway_topics) && SameInterfaces(x.interfaces, y.interfaces);
}
#endif
#if defined(VEXIS_COMPONENT_DDS)
inline bool Same(const DDSDiscoveryOptions& a, const DDSDiscoveryOptions& b) {
  return std::tie(a.server_ip, a.server_port, a.guid_prefix) == std::tie(b.server_ip, b.server_port, b.guid_prefix);
}
inline bool Same(const DDSLanOptions& a, const DDSLanOptions& b) { return a.interfaces == b.interfaces; }
inline bool Same(const DDSInternetOptions& a, const DDSInternetOptions& b) {
  return std::tie(a.interfaces, a.server_ip, a.server_port) == std::tie(b.interfaces, b.server_ip, b.server_port);
}
inline bool Same(const DDSNodeOptions& a, const DDSNodeOptions& b) { return a.interfaces == b.interfaces; }
template<class T> bool SameOptional(const std::optional<T>& a, const std::optional<T>& b) {
  return bool(a) == bool(b) && (!a || Same(*a, *b));
}
inline bool Same(const DDSManagerOptions& a, const DDSManagerOptions& b) {
  return a.zones == b.zones && a.enable_pool == b.enable_pool && SameOptional(a.discovery, b.discovery) &&
         SameOptional(a.lan, b.lan) && SameOptional(a.internet, b.internet) &&
         SameOptional(a.node, b.node);
}
template<class T> void MergeOptional(std::optional<T>& target, const std::optional<T>& requested) {
  if (!requested) return;
  if (target && !Same(*target, *requested)) throw std::invalid_argument("DDS active network/discovery configuration conflicts");
  target = requested;
}
#endif
template<class Manager, class Options>
Backend MakeBackend(Common::ChannelTransport transport, Options options) {
  Backend result{transport, [options](const std::string& id, const std::string& name) {
    return Manager::Init(id, name, options) ? std::string{} : Manager::LastError();
  }, [] {Manager::Shutdown();}};
  result.options = options;
  result.matches = [options](const std::any& other) {
    const auto* value = std::any_cast<Options>(&other);
    return value && Same(options, *value);
  };
  result.running = [] { return Manager::Ok(); };
  return result;
}
}
#if defined(VEXIS_COMPONENT_DDS)
inline Backend DDSBackend(DDSManagerOptions options = {}) {
  auto result = internal::MakeBackend<DDSManager>(Common::ChannelTransport::kDDS, options);
  result.merge = [options](const std::any& other) {
    const auto& requested = std::any_cast<const DDSManagerOptions&>(other);
    if (options.enable_pool != requested.enable_pool)
      throw std::invalid_argument("DDS enable_pool cannot change after initialization");
    auto merged = options;
    merged.zones = merged.zones | requested.zones;
    internal::MergeOptional(merged.discovery, requested.discovery);
    // Discovery affects all existing participants and cannot be added later.
    if (!internal::SameOptional(merged.discovery, options.discovery))
      throw std::invalid_argument("DDS discovery cannot change after initialization");
    internal::MergeOptional(merged.lan, requested.lan);
    internal::MergeOptional(merged.internet, requested.internet);
    internal::MergeOptional(merged.node, requested.node);
    return DDSBackend(std::move(merged));
  };
  result.extend = [options] { return Vexis::detail::DDSRuntimeAccess::Extend(options); };
  return result;
}
#endif
#if defined(VEXIS_COMPONENT_SHM)
inline Backend SHMBackend(SHMManagerOptions options = {}) {
  return internal::MakeBackend<SHMManager>(Common::ChannelTransport::kShm, std::move(options));
}
#endif
#if defined(VEXIS_COMPONENT_ZENOH)
inline Backend ZenohBackend(ZenohManagerOptions options = {}) {
  return internal::MakeBackend<ZenohManager>(Common::ChannelTransport::kZenoh, std::move(options));
}
#endif
#if defined(VEXIS_COMPONENT_LCM)
inline Backend LCMBackend(LCMManagerOptions options = {}) {
  return internal::MakeBackend<LCMManager>(Common::ChannelTransport::kLCM, std::move(options));
}
#endif
}

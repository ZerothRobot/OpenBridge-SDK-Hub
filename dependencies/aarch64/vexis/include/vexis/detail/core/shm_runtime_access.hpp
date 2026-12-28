#ifndef VEXIS_DETAIL_CORE_SHM_RUNTIME_ACCESS_HPP_
#define VEXIS_DETAIL_CORE_SHM_RUNTIME_ACCESS_HPP_

#include "vexis/transport/shm/shm_manager.h"

namespace Vexis {
namespace detail {

class ShmRuntimeAccess {
 public:
  static void AcquireEndpoint() { SHMManager::AcquireEndpoint(); }

  static void ReleaseEndpoint() { SHMManager::ReleaseEndpoint(); }

  static PthreadPool* CallbackExecutor() {
    return SHMManager::s_enable_pool_ ? SHMManager::s_pool_ : nullptr;
  }

  static std::string BuildTopicName(const std::string& topic_name) {
    return SHMManager::BuildTopicName(topic_name);
  }
};

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_CORE_SHM_RUNTIME_ACCESS_HPP_

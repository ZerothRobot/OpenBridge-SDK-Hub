#ifndef VEXIS_CORE_SHM_MANAGER_H_
#define VEXIS_CORE_SHM_MANAGER_H_

#include "vexis/base/time_types.h"

#include <cstddef>
#include <mutex>
#include <string>

struct SHMManagerOptions {
  bool enable_pool{false};
};

namespace Vexis {
class PthreadPool;
namespace detail {
class ShmRuntimeAccess;
}
}

class SHMManager {
public:
  static bool Init(std::string app_id,
                   std::string node_name,
                   const SHMManagerOptions& options = {});
  static void Shutdown();
  static bool Ok();
  static std::string LastError();
  static Common::Time Now(bool is_steady = false);
  static bool UnlinkTopic(const std::string& topic_name);

private:
  static std::string BuildTopicName(const std::string& topic_name);
  static void AcquireEndpoint();
  static void ReleaseEndpoint();

  static Vexis::PthreadPool* s_pool_;
  static bool s_enable_pool_;
  static bool s_pool_acquired_;

  static bool PreparePoolReleaseLocked();
  static std::mutex s_lifecycle_mutex_;
  static size_t s_endpoint_users_;
  static bool s_shutdown_requested_;
  static bool s_init_ok_;
  static std::string s_last_error_;
  static std::string s_app_id_;
  static std::string s_node_name_;
  friend class Vexis::detail::ShmRuntimeAccess;
};


namespace Vexis {
using ::SHMManagerOptions;
using ::SHMManager;
}  // namespace Vexis

#endif  // VEXIS_CORE_SHM_MANAGER_H_

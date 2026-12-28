#pragma once
#include "vexis/base/channel_types.h"
#include <functional>
#include <any>
#include <atomic>
#include <memory>
#include <string>
#include <vector>

namespace Vexis::Comms {
struct NodeIdentity { const char* app_id; const char* node_name; };

// Backend callbacks run only at startup/shutdown, never on the data path.
// This representation is independent of the linked transport components.
struct Backend {
  Common::ChannelTransport transport;
  std::function<std::string(const std::string&, const std::string&)> start;
  std::function<void()> stop;
  std::any options;
  std::function<bool(const std::any&)> matches;
  std::function<Backend(const std::any&)> merge;
  std::function<std::string()> extend;
  std::function<bool()> running;
};
struct RuntimeOptions {
  std::string topic_namespace;
  std::vector<Backend> backends;
};
class Runtime {
 public:
  static std::shared_ptr<Runtime> Create(NodeIdentity identity, RuntimeOptions options);
  static std::shared_ptr<Runtime> Failed(NodeIdentity identity, std::string error);
  ~Runtime();
  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;
  bool Ok() const noexcept { return error_.empty() && active_; }
  const std::string& LastError() const noexcept { return error_; }
  const std::string& app_id() const noexcept { return app_id_; }
  const std::string& node_name() const noexcept { return node_name_; }
  std::string topic(const std::string& name) const { return prefix_ + name; }
  bool HasBackend(Common::ChannelTransport transport) const noexcept;
 private:
  explicit Runtime(NodeIdentity identity);
  std::string app_id_, node_name_, prefix_, error_;
  std::vector<Backend> backends_;
  bool active_{};
  std::atomic<unsigned> backend_mask_{0};
};
namespace internal {
using RuntimePtr = std::shared_ptr<Runtime>;
RuntimePtr InitializeNode(NodeIdentity identity, RuntimeOptions options);
RuntimePtr CurrentRuntime();
void RequireRuntime(const RuntimePtr& runtime);
void RequireBackend(const RuntimePtr& runtime, Common::ChannelTransport transport);
}
namespace dev {
// Omitted identity reuses the active process. Shutdown releases only dev's lease.
bool Init(RuntimeOptions options);
bool Init(std::string app_id, std::string node_name, RuntimeOptions options = {});
void Shutdown();
std::string LastError();
}
}

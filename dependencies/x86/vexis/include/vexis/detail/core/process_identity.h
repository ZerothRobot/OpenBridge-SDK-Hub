#ifndef VEXIS_CORE_PROCESS_IDENTITY_H_
#define VEXIS_CORE_PROCESS_IDENTITY_H_

#include <cstdint>
#include <string>

namespace Vexis::detail {

enum class ProcessIdentityOwner : std::uint8_t {
  kDds = 0,
  kZenoh,
  kShm,
  kLcm,
  kComms,
};

struct ProcessIdentity {
  std::string app_id;
  std::string node_name;
  bool available{false};
  bool consistent{true};
};

// Internal registry shared by communication managers. Applications configure
// identity only through Manager::Init().
bool RegisterProcessIdentity(ProcessIdentityOwner owner,
                             const std::string& app_id,
                             const std::string& node_name);
void UnregisterProcessIdentity(ProcessIdentityOwner owner);
ProcessIdentity GetProcessIdentity();

// Reserve an identity before opening transport resources. On failed startup,
// release only the registration added here, never an existing owner's lease.
class ProcessIdentityRegistration {
 public:
  ProcessIdentityRegistration(ProcessIdentityOwner owner,
                              const std::string& app_id,
                              const std::string& node_name);
  ~ProcessIdentityRegistration() {
    if (inserted_) UnregisterProcessIdentity(owner_);
  }
  ProcessIdentityRegistration(const ProcessIdentityRegistration&) = delete;
  ProcessIdentityRegistration& operator=(const ProcessIdentityRegistration&) = delete;
  explicit operator bool() const { return accepted_; }
  void Commit() { inserted_ = false; }

 private:
  ProcessIdentityOwner owner_;
  bool accepted_{false};
  bool inserted_{false};
};

}  // namespace Vexis::detail

#endif  // VEXIS_CORE_PROCESS_IDENTITY_H_

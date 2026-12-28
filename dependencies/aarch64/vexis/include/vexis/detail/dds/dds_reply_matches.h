#ifndef VEXIS_DETAIL_DDS_DDS_REPLY_MATCHES_H_
#define VEXIS_DETAIL_DDS_DDS_REPLY_MATCHES_H_

#include <fastdds/rtps/common/Guid.hpp>
#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <set>

#include "vexis/detail/timer_scheduler.h"

namespace Vexis::detail {

// Defers DDS reply writes briefly when the requester's reply reader has not
// finished matching on the server side yet.
class DDSReplyMatches : public std::enable_shared_from_this<DDSReplyMatches> {
 public:
  using Guid = eprosima::fastdds::rtps::GUID_t;

  // Match exact reader GUID when advertised (Vexis / rmw_fastrtps); otherwise
  // fall back to the requester's participant prefix (e.g. rmw_cyclonedds).
  static bool MatchesTarget(const Guid& reader, const Guid& target) noexcept {
    return target.entityId.is_reader()
               ? reader == target
               : reader.guidPrefix == target.guidPrefix;
  }

  ~DDSReplyMatches();
  bool Contains(const Guid& target);
  void Update(const Guid& reader, bool matched);
  void WhenMatched(const Guid& target, std::function<void(bool)> reply);

 private:
  using Clock = std::chrono::steady_clock;
  struct Pending {
    Guid target;
    Clock::time_point deadline;
    std::function<void(bool)> reply;
  };

  bool ContainsLocked(const Guid& target) const noexcept;
  bool ArmTimerLocked(Clock::time_point target, ScheduledTaskId* old_timer);
  void Drain();

  std::mutex mutex_;
  std::set<Guid> readers_;
  std::deque<Pending> pending_;
  ScheduledTaskId timer_{kInvalidScheduledTaskId};
  Clock::time_point timer_deadline_{Clock::time_point::max()};
};

}  // namespace Vexis::detail
#endif

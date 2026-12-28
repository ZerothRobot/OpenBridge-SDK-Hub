#ifndef VEXIS_DETAIL_BASE_CLOCK_PROVIDER_H_
#define VEXIS_DETAIL_BASE_CLOCK_PROVIDER_H_

#include <functional>
#include <memory>
#include <string>

#include "vexis/base/time_types.h"

namespace Common {
class ChannelBase;
}

namespace Vexis::detail {

using ClockSampleCallback =
    std::function<void(Common::Time sim_stamp, Common::Time real_stamp)>;

using ClockTopicSubscriberFactory =
    std::unique_ptr<Common::ChannelBase> (*)(const std::string& topic_name,
                                             ClockSampleCallback callback);

void RegisterClockTopicSubscriberFactory(
    ClockTopicSubscriberFactory factory) noexcept;

}  // namespace Vexis::detail

#endif  // VEXIS_DETAIL_BASE_CLOCK_PROVIDER_H_

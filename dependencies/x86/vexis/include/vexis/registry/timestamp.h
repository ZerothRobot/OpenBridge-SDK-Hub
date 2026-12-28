#pragma once

#include <functional>
#include <memory>
#include <string>

#include "vexis/base/time_types.h"

namespace Vexis::ChannelRegistry {

using TimestampExtractor = std::function<Common::Time(const void*)>;

bool RegisterTimestampExtractor(const std::string& type_name,
                                TimestampExtractor extractor);
bool HasTimestampExtractor(const std::string& type_name);
// One immutable registration per batch. User code runs outside the registry lock.
std::shared_ptr<const TimestampExtractor> AcquireTimestampExtractor(
    const std::string& type_name);
TimestampExtractor GetTimestampExtractor(const std::string& type_name);
Common::Time ExtractTimestamp(const std::shared_ptr<void>& msg,
                              const std::string& type_name);
// 对临时借用的消息对象同步提取时间戳。注册的 extractor 不得保存 msg。
Common::Time ExtractTimestamp(const void* msg, const std::string& type_name);

}  // namespace Vexis::ChannelRegistry

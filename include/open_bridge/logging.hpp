#pragma once
#include <functional>
#include <string>

namespace open_bridge::sdk::logging {

enum class Level { Info, Warn, Error };

// Thread-safe log sink. Applications (e.g. open_bridge_motion) can route SDK logs
// into Vexis LogCtl without forcing SDK or deploy to depend on Vexis::Log.
using Sink = std::function<void(Level level, const char* component, const std::string& message)>;

Sink set_sink(Sink sink);
void write(Level level, const char* component, const std::string& message);

inline void info(const char* component, const std::string& message) {
    write(Level::Info, component, message);
}
inline void warn(const char* component, const std::string& message) {
    write(Level::Warn, component, message);
}
inline void error(const char* component, const std::string& message) {
    write(Level::Error, component, message);
}

}  // namespace open_bridge::sdk::logging

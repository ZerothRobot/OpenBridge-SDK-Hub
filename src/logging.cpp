#include "open_bridge/logging.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <iostream>
#include <mutex>

namespace open_bridge::sdk::logging {
namespace {

std::mutex sink_mutex;
Sink active_sink;

const char* level_tag(Level level) {
    switch (level) {
    case Level::Info: return "INFO";
    case Level::Warn: return "WARN";
    case Level::Error: return "ERROR";
    }
    return "INFO";
}

}  // namespace

Sink set_sink(Sink sink) {
    std::lock_guard<std::mutex> lock(sink_mutex);
    Sink previous = std::move(active_sink);
    active_sink = std::move(sink);
    return previous;
}

void write(Level level, const char* component, const std::string& message) {
    Sink sink;
    {
        std::lock_guard<std::mutex> lock(sink_mutex);
        sink = active_sink;
    }
    if (sink) {
        sink(level, component, message);
        return;
    }
    std::lock_guard<std::mutex> lock(sink_mutex);
    std::clog << '[' << level_tag(level) << "][" << component << "] mono_ns=" << monotonic_ns()
              << ' ' << message << '\n';
}

}  // namespace open_bridge::sdk::logging

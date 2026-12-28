#pragma once
#include <atomic>
#include <csignal>
#include <string>

namespace open_bridge::sdk::internal {

void bind_isolated_thread(unsigned slot, const char* name, int priority);
void bind_model_thread();

// Opt-in single-instance host lock (used by standard mode or when enabled in Options).
class ProcessLock {
public:
    explicit ProcessLock(const std::string& key);
    ~ProcessLock();
    ProcessLock(const ProcessLock&) = delete;
    ProcessLock& operator=(const ProcessLock&) = delete;

private:
    int fd_{-1};
};

// Scoped SIGINT/SIGTERM waiter (ref-counted so concurrent waits do not clobber handlers).
class WaitSignals {
public:
    WaitSignals();
    ~WaitSignals();
    WaitSignals(const WaitSignals&) = delete;
    WaitSignals& operator=(const WaitSignals&) = delete;
    bool stopped() const noexcept;

private:
    bool installed_{false};
};

}  // namespace open_bridge::sdk::internal

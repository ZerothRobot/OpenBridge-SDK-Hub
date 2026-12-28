#pragma once
#include <chrono>
#include <csignal>
// The executable owns Ctrl+C / SIGTERM and its optional run duration.
class RunContext {
public:
    RunContext();
    ~RunContext();
    void limit(double seconds);
    bool running() const;
    RunContext(const RunContext&)=delete;
    RunContext& operator=(const RunContext&)=delete;
private:
    std::chrono::steady_clock::time_point end_{std::chrono::steady_clock::time_point::max()};
    struct sigaction interrupt_{},terminate_{};
};

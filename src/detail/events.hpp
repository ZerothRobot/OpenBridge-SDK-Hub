#pragma once
#include <cstdint>
#include <poll.h>
#include <vector>

namespace open_bridge::sdk::internal {

class Wakeup {
public:
    Wakeup();
    ~Wakeup();
    Wakeup(const Wakeup&) = delete;
    Wakeup& operator=(const Wakeup&) = delete;
    int fd() const noexcept { return fd_; }
    void notify() noexcept;
    bool consume();

private:
    int fd_;
};

class PeriodicTimer {
public:
    explicit PeriodicTimer(double hz);
    ~PeriodicTimer();
    PeriodicTimer(const PeriodicTimer&) = delete;
    PeriodicTimer& operator=(const PeriodicTimer&) = delete;
    int fd() const noexcept { return fd_; }
    bool consume();

private:
    int fd_;
};

class PollSet {
public:
    explicit PollSet(const std::vector<int>& fds);
    const std::vector<bool>& wait(int timeout_ms = 50);

private:
    std::vector<pollfd> descriptors_;
    std::vector<bool> ready_;
};

}  // namespace open_bridge::sdk::internal

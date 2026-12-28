#include "detail/events.hpp"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <sys/eventfd.h>
#include <sys/timerfd.h>
#include <unistd.h>

namespace open_bridge::sdk::internal {
namespace {

[[noreturn]] void fail(const char* context) {
    throw std::runtime_error(std::string(context) + ": " + std::strerror(errno));
}

bool drain(int fd) {
    std::uint64_t count{};
    ssize_t n;
    do {
        n = ::read(fd, &count, sizeof(count));
    } while (n < 0 && errno == EINTR);
    if (n < 0 && errno == EAGAIN) return false;
    if (n != sizeof(count)) fail("read readiness handle");
    return true;
}

}  // namespace

Wakeup::Wakeup() : fd_(::eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)) {
    if (fd_ < 0) fail("eventfd");
}

Wakeup::~Wakeup() { ::close(fd_); }

void Wakeup::notify() noexcept {
    const std::uint64_t one = 1;
    while (::write(fd_, &one, sizeof(one)) < 0 && errno == EINTR) {}
}

bool Wakeup::consume() { return drain(fd_); }

PeriodicTimer::PeriodicTimer(double hz) {
    const double period_ns = 1e9 / hz;
    if (!std::isfinite(hz) || period_ns < 1.0 ||
        period_ns >= double(std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument("invalid periodic timer frequency");
    }
    const auto ns = std::int64_t(period_ns);
    const timespec period{ns / 1000000000LL, ns % 1000000000LL};
    const itimerspec spec{period, period};
    fd_ = ::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC);
    if (fd_ < 0) fail("timerfd_create");
    if (::timerfd_settime(fd_, 0, &spec, nullptr) < 0) {
        const int error = errno;
        ::close(fd_);
        errno = error;
        fail("timerfd_settime");
    }
}

PeriodicTimer::~PeriodicTimer() { ::close(fd_); }

bool PeriodicTimer::consume() { return drain(fd_); }

PollSet::PollSet(const std::vector<int>& fds) : descriptors_(fds.size()), ready_(fds.size()) {
    for (std::size_t i = 0; i < fds.size(); ++i) descriptors_[i] = {fds[i], POLLIN, 0};
}

const std::vector<bool>& PollSet::wait(int timeout_ms) {
    std::fill(ready_.begin(), ready_.end(), false);
    if (::poll(descriptors_.data(), descriptors_.size(), timeout_ms) < 0) {
        if (errno == EINTR) return ready_;
        fail("poll");
    }
    for (std::size_t i = 0; i < descriptors_.size(); ++i) {
        const auto flags = descriptors_[i].revents;
        if (flags & (POLLERR | POLLHUP | POLLNVAL)) {
            throw std::runtime_error("input disconnected/error, fd=" +
                                     std::to_string(descriptors_[i].fd));
        }
        ready_[i] = (flags & POLLIN) != 0;
    }
    return ready_;
}

}  // namespace open_bridge::sdk::internal

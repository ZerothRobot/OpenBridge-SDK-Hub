#include "detail/runtime.hpp"
#include "open_bridge/internal/standard_robot.hpp"
#include "open_bridge/logging.hpp"
#include "vexis/base/managed_thread.h"
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <mutex>
#include <pthread.h>
#include <sched.h>
#include <sstream>
#include <stdexcept>
#include <sys/file.h>
#include <unistd.h>

namespace open_bridge::sdk::internal {
namespace {

std::mutex signal_mutex;
int signal_ref_count = 0;
struct sigaction prev_sigint{};
struct sigaction prev_sigterm{};
volatile std::sig_atomic_t signal_flag = 0;

void handle_signal(int sig) { signal_flag = sig; }

int isolated_cpu(unsigned slot) {
    std::ifstream file("/sys/devices/system/cpu/isolated");
    std::string list, range;
    if (!std::getline(file, list) || list.empty()) return -1;
    std::istringstream ranges(list);
    try {
        while (std::getline(ranges, range, ',')) {
            if (range.empty()) continue;
            const auto dash = range.find('-');
            const int first = std::stoi(range);
            const int last = dash == std::string::npos ? first : std::stoi(range.substr(dash + 1));
            if (first < 0 || last < first || last >= CPU_SETSIZE) return -1;
            const auto count = static_cast<unsigned>(last - first + 1);
            if (slot < count) return first + static_cast<int>(slot);
            slot -= count;
        }
    } catch (const std::exception& e) {
        logging::warn("process", std::string("event=thread_affinity_parse_failed reason=") + e.what());
    }
    return -1;
}

}  // namespace

void prepare_motion_reception() {
    const int cpu = isolated_cpu(0);
    if (cpu < 0) return;
    if (!Vexis::ThreadRuntime::ConfigureCallbackThread(cpu, 50))
        logging::warn("process", "event=callback_thread_config_failed cpu=" + std::to_string(cpu));
    if (!Vexis::ThreadRuntime::ConfigureReceiveThread(cpu, 60))
        logging::warn("process", "event=receive_thread_config_failed reason=already_started_or_invalid_cpu cpu=" +
                                 std::to_string(cpu));
}

void bind_isolated_thread(unsigned slot, const char* name, int priority) {
    const int cpu = isolated_cpu(slot);
    if (cpu < 0) return;
    cpu_set_t mask;
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    const int err = pthread_setaffinity_np(pthread_self(), sizeof(mask), &mask);
    const auto msg = std::string("event=thread_affinity thread=") + name + " cpu=" + std::to_string(cpu);
    if (err) {
        logging::warn("process", msg + " error=" + std::strerror(err));
        return;
    }
    sched_param param{};
    param.sched_priority = priority;
    const auto request = msg + " policy=SCHED_FIFO priority=" + std::to_string(priority);
    if (const int error = pthread_setschedparam(pthread_self(), SCHED_FIFO, &param))
        logging::warn("process", request + " error=" + std::strerror(error));
    else
        logging::info("process", request);
}

void bind_model_thread() {
    std::ifstream board("/sys/firmware/devicetree/base/compatible");
    std::string compatible;
    do {
        if (!std::getline(board, compatible, '\0')) return;
    } while (compatible != "rockchip,rk3588");

    // RK3588: leave CPUs 6 and 7 to transport and control. Keep normal scheduling.
    cpu_set_t mask;
    const auto self = pthread_self();
    const std::string event = "event=thread_affinity thread=m3-model";
    if (const int err = pthread_getaffinity_np(self, sizeof(mask), &mask)) {
        logging::warn("process", event + " error=" + std::strerror(err));
        return;
    }
    const int cpu = CPU_ISSET(5, &mask) ? 5 : 4;
    if (!CPU_ISSET(cpu, &mask)) {
        logging::warn("process", event + " error=no_allowed_big_cpu");
        return;
    }
    CPU_ZERO(&mask);
    CPU_SET(cpu, &mask);
    const auto msg = event + " cpu=" + std::to_string(cpu);
    if (const int err = pthread_setaffinity_np(self, sizeof(mask), &mask))
        logging::warn("process", msg + " error=" + std::strerror(err));
    else
        logging::info("process", msg);
}

ProcessLock::ProcessLock(const std::string& key) {
    const auto path = "/tmp/open_bridge-uid" + std::to_string(::geteuid()) + "-" + key + ".lock";
    fd_ = ::open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC | O_NOFOLLOW, 0600);
    if (fd_ < 0) throw std::runtime_error("cannot open process lock: " + path);
    if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
        ::close(fd_);
        fd_ = -1;
        throw std::runtime_error("role already running: " + key);
    }
}

ProcessLock::~ProcessLock() {
    if (fd_ >= 0) ::close(fd_);
}

WaitSignals::WaitSignals() {
    std::lock_guard<std::mutex> lock(signal_mutex);
    if (signal_ref_count == 0) {
        signal_flag = 0;
        struct sigaction action{};
        action.sa_handler = handle_signal;
        sigemptyset(&action.sa_mask);
        action.sa_flags = SA_RESTART;
        ::sigaction(SIGINT, &action, &prev_sigint);
        ::sigaction(SIGTERM, &action, &prev_sigterm);
    }
    ++signal_ref_count;
    installed_ = true;
}

WaitSignals::~WaitSignals() {
    if (!installed_) return;
    std::lock_guard<std::mutex> lock(signal_mutex);
    if (--signal_ref_count == 0) {
        ::sigaction(SIGINT, &prev_sigint, nullptr);
        ::sigaction(SIGTERM, &prev_sigterm, nullptr);
    }
}

bool WaitSignals::stopped() const noexcept { return signal_flag != 0; }

}  // namespace open_bridge::sdk::internal

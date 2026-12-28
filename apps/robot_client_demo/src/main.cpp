#include <open_bridge/robot_client.hpp>

#include <poll.h>
#include <termios.h>
#include <unistd.h>

#include <array>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <exception>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

namespace {

using namespace open_bridge::sdk;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr double kLinearX = 0.20;
constexpr double kLinearY = 0.15;
constexpr double kAngularZ = 0.50;
constexpr auto kKeyHold = 300ms;
constexpr auto kPublishPeriod = 50ms;

volatile std::sig_atomic_t stop_requested = 0;

void on_signal(int) { stop_requested = 1; }

class TerminalMode {
public:
    TerminalMode() {
        if (!::isatty(STDIN_FILENO)) {
            throw std::runtime_error("interactive terminal (TTY) is required for keyboard control");
        }
        if (::tcgetattr(STDIN_FILENO, &original_) != 0) {
            throw std::runtime_error("failed to read terminal attributes");
        }
        termios raw = original_;
        raw.c_lflag &= static_cast<tcflag_t>(~(ICANON | ECHO));
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        if (::tcsetattr(STDIN_FILENO, TCSANOW, &raw) != 0) {
            throw std::runtime_error("failed to configure terminal mode");
        }
        active_ = true;
    }

    ~TerminalMode() {
        if (active_) {
            (void)::tcsetattr(STDIN_FILENO, TCSANOW, &original_);
        }
    }

    TerminalMode(const TerminalMode&) = delete;
    TerminalMode& operator=(const TerminalMode&) = delete;

private:
    termios original_{};
    bool active_{false};
};

struct AxisInput {
    double value{0.0};
    Clock::time_point expires_at{};

    void set(double v, Clock::time_point now) {
        value = v;
        expires_at = now + kKeyHold;
    }

    void clear() {
        value = 0.0;
        expires_at = {};
    }

    void expire(Clock::time_point now) {
        if (value != 0.0 && now >= expires_at) {
            clear();
        }
    }
};

struct VelocityInput {
    AxisInput vx;
    AxisInput vy;
    AxisInput vyaw;

    void clear() {
        vx.clear();
        vy.clear();
        vyaw.clear();
    }

    void expire(Clock::time_point now) {
        vx.expire(now);
        vy.expire(now);
        vyaw.expire(now);
    }

    bool moving() const { return vx.value != 0.0 || vy.value != 0.0 || vyaw.value != 0.0; }
};

bool locomotion_active(const RobotClient& robot) {
    const auto strategy = robot.strategy_status();
    return robot.robot_state() == RobotState::StrategyRunning &&
           (strategy == RobotStrategy::Walk || strategy == RobotStrategy::Stride);
}

bool joystick_has_priority(std::optional<VelocitySource> source) {
    return source == VelocitySource::Joystick || source == VelocitySource::JoystickHold ||
           source == VelocitySource::JoystickLatched;
}

template<class State, std::size_t N>
std::string_view state_name(std::optional<State> state, const std::string_view (&names)[N]) {
    if (!state) return "waiting";
    const auto index = static_cast<std::size_t>(*state);
    return index < N ? names[index] : "unknown";
}

std::string format_status(const RobotClient& robot, const VelocityInput& input, std::string_view note) {
    constexpr std::string_view states[] = {
        "disabled", "enabling", "enabled", "standing_up", "standing", "strategy_running",
        "disabling", "fault", "powered_off", "powering_on", "powering_off",
    };
    constexpr std::string_view strategies[] = {
        "none", "walk", "mengguwu", "backflip", "breaking", "stride", "vr_teleop",
    };
    constexpr std::string_view vr[]{"idle", "preparing", "active", "returning"};
    constexpr std::string_view sources[] = {
        "idle", "cmd_vel", "joystick", "joy_hold", "joy_latched",
    };

    std::array<char, 64> vel{};
    std::snprintf(vel.data(), vel.size(), "vx=%+.2f vy=%+.2f vyaw=%+.2f",
                  input.vx.value, input.vy.value, input.vyaw.value);

    std::string line;
    const auto state = robot.robot_state();
    line += "State: ";
    line += state == RobotState::PreRun ? "pre_run" : state_name(state, states);
    line += " | Strategy: ";
    line += state_name(robot.strategy_status(), strategies);
    line += " | Battery: ";
    const auto battery = robot.battery_state();
    if (battery && battery->present && battery->percentage >= 0 && battery->percentage <= 1)
        line += std::to_string(std::lround(100 * battery->percentage)) + "%";
    else line += "--";
    line += "\033[K\nVR: ";
    line += state_name(robot.vr_teleop_state(), vr);
    line += " | Source: ";
    line += state_name(robot.velocity_source(), sources);
    line += "\033[K\nCmd: ";
    line += vel.data();
    line += "\033[K\nRequest: ";
    line += note;
    return line;
}

void print_usage(std::ostream& out) {
    out << "Usage: robot_client_demo [--interface NAME] [--namespace NAME]\n";
}

void print_controls(std::ostream& out) {
    out << "OpenBridge Robot Client Demo 0.11.0\n"
           "  State : Z = enable | X = stand | C = walk | B = stride | V = disable\n"
           "  Move  : W/S = forward/back (" << kLinearX << " m/s) | "
           "A/D = left/right (" << kLinearY << " m/s) | "
           "Q/E = turn left/right (" << kAngularZ << " rad/s)\n"
           "  Stop  : Space = zero velocity | Esc / Ctrl+C = quit\n\n";
}

bool read_key(char& out, int timeout_ms) {
    pollfd pfd{STDIN_FILENO, POLLIN, 0};
    const int ready = ::poll(&pfd, 1, timeout_ms);
    if (ready <= 0 || (pfd.revents & POLLIN) == 0) return false;
    const ssize_t count = ::read(STDIN_FILENO, &out, 1);
    return count == 1;
}

bool is_escape_sequence() {
    char next = 0;
    if (!read_key(next, 10)) return false;
    if (next == '[' || next == 'O') {
        // Drain remaining bytes of an ANSI escape sequence (e.g. arrow keys).
        char discard = 0;
        for (int i = 0; i < 6 && read_key(discard, 2); ++i) {
            if ((discard >= '@' && discard <= '~')) break;
        }
    }
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    RobotClientOptions options;
    if (argc == 2 && std::string_view(argv[1]) == "--help") {
        print_usage(std::cout);
        print_controls(std::cout);
        return 0;
    }
    for (int i = 1; i < argc; ++i) {
        const std::string_view option(argv[i]);
        if (++i >= argc || !argv[i][0]) {
            print_usage(std::cerr);
            return 2;
        }
        if (option == "--interface") options.interfaces = {argv[i]};
        else if (option == "--namespace") options.topic_namespace = argv[i];
        else {
            print_usage(std::cerr);
            return 2;
        }
    }

    try {
        struct sigaction action {};
        action.sa_handler = on_signal;
        sigemptyset(&action.sa_mask);
        sigaction(SIGINT, &action, nullptr);
        sigaction(SIGTERM, &action, nullptr);

        RobotClient robot(options);
        TerminalMode terminal;
        print_controls(std::cout);

        VelocityInput input;
        bool sending_velocity = false;
        Clock::time_point last_publish{};
        std::string note = "Ready";
        std::string last_rendered;
        const auto stop_motion = [&] {
            input.clear();
            if (sending_velocity) {
                if (!joystick_has_priority(robot.velocity_source())) (void)robot.stop_velocity();
                sending_velocity = false;
            }
        };

        while (!stop_requested) {
            char raw = 0;
            bool velocity_updated = false;
            if (read_key(raw, 20)) {
                const auto now = Clock::now();
                if (raw == '\x1b') {
                    if (!is_escape_sequence()) break;
                } else {
                    const char key = static_cast<char>(std::tolower(static_cast<unsigned char>(raw)));
                    const bool in_walk = locomotion_active(robot);
                    switch (key) {
                        case 'z':
                            note = robot.enable_motors() ? "Enable requested" : "Enable request not sent";
                            break;
                        case 'x':
                            stop_motion();
                            note = robot.stand() ? "Stand requested" : "Stand request not sent";
                            break;
                        case 'c':
                            input.clear();
                            note = robot.walk() ? "Walk requested" : "Walk request not sent";
                            break;
                        case 'b':
                            stop_motion();
                            note = robot.stride() ? "Stride requested" : "Stride request not sent";
                            break;
                        case 'v':
                            stop_motion();
                            note = robot.disable_motors() ? "Disable requested" : "Disable request not sent";
                            break;
                        case ' ':
                            input.clear();
                            sending_velocity = false;
                            if (joystick_has_priority(robot.velocity_source())) note = "Joystick has priority";
                            else note = robot.stop_velocity() ? "Zero velocity requested" : "Zero request not sent";
                            break;
                        case 'w':
                        case 's':
                        case 'a':
                        case 'd':
                        case 'q':
                        case 'e':
                            if (!in_walk) {
                                note = "Press C to enter Walk first";
                            } else if (joystick_has_priority(robot.velocity_source())) {
                                input.clear();
                                note = "Joystick has priority";
                            } else {
                                if (key == 'w') input.vx.set(+kLinearX, now);
                                else if (key == 's') input.vx.set(-kLinearX, now);
                                else if (key == 'a') input.vy.set(+kLinearY, now);
                                else if (key == 'd') input.vy.set(-kLinearY, now);
                                else if (key == 'q') input.vyaw.set(+kAngularZ, now);
                                else if (key == 'e') input.vyaw.set(-kAngularZ, now);
                                velocity_updated = true;
                                note = "Driving";
                            }
                            break;
                        default:
                            break;
                    }
                }
            }

            const auto now = Clock::now();
            const bool in_walk = locomotion_active(robot);
            const auto source = robot.velocity_source();
            if (!in_walk) {
                if (input.moving() || sending_velocity) {
                    input.clear();
                    sending_velocity = false;
                }
            } else if (joystick_has_priority(source)) {
                if (input.moving() || sending_velocity) {
                    input.clear();
                    sending_velocity = false;
                    note = "Joystick took over";
                }
            } else {
                input.expire(now);
                if (input.moving()) {
                    if (velocity_updated || !sending_velocity || now - last_publish >= kPublishPeriod) {
                        if (robot.set_velocity(input.vx.value, input.vy.value, input.vyaw.value)) {
                            sending_velocity = true;
                            last_publish = now;
                        } else {
                            note = "Could not send cmd_vel";
                        }
                    }
                } else if (sending_velocity) {
                    (void)robot.stop_velocity();
                    sending_velocity = false;
                    note = "Zero velocity requested";
                }
            }

            const auto rendered = format_status(robot, input, note);
            if (rendered != last_rendered) {
                if (!last_rendered.empty()) std::cout << "\033[3A\r";
                std::cout << rendered << "\033[K" << std::flush;
                last_rendered = rendered;
            }
        }

        if (sending_velocity && !joystick_has_priority(robot.velocity_source())) {
            (void)robot.stop_velocity();
        }
        std::cout << "\nExited.\n";
    } catch (const std::exception& error) {
        std::cerr << "robot_client_demo: " << error.what() << '\n';
        return 1;
    }
}

#include "application.hpp"
#include "run_walk.hpp"
#include "vexis/base/rate.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <iostream>

namespace sdk = open_bridge::sdk;
namespace deploy_app = open_bridge::deploy_app;
using open_bridge::sdk::LocalOverride;
using open_bridge::sdk::MotorMode;

const char* Application::name(State s) {
    switch (s) {
    case State::Disabled: return "disabled";
    case State::Enabling: return "enabling";
    case State::Enabled: return "enabled";
    case State::StandingUp: return "standing_up";
    case State::Standing: return "standing";
    case State::Walking: return "walking";
    case State::Disabling: return "disabling";
    case State::PoweredOff: return "powered_off";
    case State::Fault: return "fault";
    }
    return "unknown";
}

Application::Application(sdk::Robot& robot, const AppOptions& o)
    : robot_(robot),
      options_(o) {
    states_.Define({State::Disabled, State::Fault}, Event::Enable, State::Enabling);
    states_.Define(State::Enabling, Event::Enabled, State::Enabled);
    states_.Define({State::Enabled, State::Standing, State::Walking}, Event::Stand, State::StandingUp);
    states_.Define(State::StandingUp, Event::Stood, State::Standing);
    states_.Define(State::Standing, Event::Walk, State::Walking);
    const auto all = {
        State::Disabled, State::Enabling, State::Enabled, State::StandingUp, State::Standing,
        State::Walking, State::Disabling, State::PoweredOff, State::Fault};
    states_.Define(all, Event::Disable, State::Disabling);
    states_.Define(all, Event::Failure, State::Fault);
    states_.Define(all, Event::ObservedOff, State::PoweredOff);
    states_.Define(all, Event::ObservedDisabled, State::Disabled);
    states_.BindStateChanged([](State before, State after) {
        std::cout << "state: " << name(before) << " -> " << name(after) << std::endl;
    });
    std::cout << "ready; waiting for Joy (L1+X enable, L1+A stand, L1+B Walk)" << std::endl;
}

Application::~Application() {
    try {
        shutdown();
    } catch (const std::exception& e) {
        std::cerr << "shutdown: " << e.what() << std::endl;
    }
}

void Application::start_fault_stop_worker() {
    worker_state_ = State::Disabling;
    worker_success_ = Event::Failure;
    states_.Trigger(Event::Disable);
    worker_ = std::async(std::launch::async, [this] {
        if (walk_) walk_->stop();
        robot_.stop_control();
        robot_.disable_motors();
    });
}

void Application::request_fault_stop() {
    if (stand_task_) {
        stand_task_->cancel();
        stand_task_.reset();
    }
    if (walk_) walk_->stop();
    robot_.stop_control();

    if (worker_.valid()) {
        fault_stop_pending_ = true;
        return;
    }
    start_fault_stop_worker();
}

void Application::handle_command(JoyCommand command) {
    std::cout << "joy_command=" << static_cast<int>(command)
              << " state=" << name(states_.Current()) << std::endl;
    if (worker_.valid() || stand_task_) {
        std::cout << "busy; command ignored" << std::endl;
        return;
    }
    const auto event = command == JoyCommand::Enable ? Event::Enable
                       : command == JoyCommand::Stand ? Event::Stand : Event::Walk;
    if (!states_.CanTrigger(event)) {
        std::cout << "command not allowed in current state" << std::endl;
        return;
    }
    if (command == JoyCommand::Walk) {
        try {
            if (!walk_) {
                walk_ = robot_.make_model<deploy_app::WalkModel>(
                    options_.model, options_.walk_joints, options_.default_position);
            }
            start_walk(robot_, *walk_, options_);
            states_.Trigger(Event::Walk);
        } catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
            request_fault_stop();
        }
        return;
    }
    if (command == JoyCommand::Stand) {
        try {
            // Leave the current policy running if the SDK rejects the path.
            auto task = robot_.reset_joints_async();
            if (task.done()) {
                const auto result = task.wait();
                if (!result.success) {
                    std::cerr << "stand rejected: " << result.message << std::endl;
                    return;
                }
            }
            if (walk_) walk_->stop();
            states_.Trigger(Event::Stand);
            stand_task_ = std::move(task);
        } catch (const std::exception& e) {
            std::cerr << e.what() << std::endl;
            states_.Trigger(Event::Failure);
        }
        return;
    }
    states_.Trigger(event);
    worker_state_ = states_.Current();
    worker_success_ = Event::Enabled;
    worker_ = std::async(std::launch::async, [this] { robot_.enable_motors(); });
}

void Application::handle_joystick(const sdk::JoyData& joy, bool initial_event) {
    const auto pressed = [&](std::size_t i) {
        return joy.connected && i < joy.button_count && joy.buttons[i] != 0;
    };
    const bool x = pressed(6) && pressed(4);
    const bool a = pressed(6) && pressed(1);
    const bool b = pressed(6) && pressed(0);
    const bool initial = initial_event || !connected_ || !joy.connected;
    std::optional<JoyCommand> command;
    const auto state = states_.Current();
    if (!initial) {
        if (x && !x_ && (state == State::Disabled || state == State::Fault)) {
            command = JoyCommand::Enable;
        } else if ((a && !a_) || (b && !b_ && state == State::Walking)) {
            command = JoyCommand::Stand;
        } else if (b && !b_ && state == State::Standing) {
            command = JoyCommand::Walk;
        }
    }
    connected_ = joy.connected;
    x_ = x;
    a_ = a;
    b_ = b;
    if (walk_ && state == State::Walking) {
        std::array<double, 3> speed{};
        if (joy.connected) {
            const auto axis = [&](std::size_t i, float fallback = 0.0f) {
                return i < joy.axis_count ? static_cast<double>(joy.axes[i]) : static_cast<double>(fallback);
            };
            speed = {axis(1), axis(2), (axis(5, 1.0f) - axis(4, 1.0f)) / 2.0};
            for (std::size_t i = 0; i < 3; ++i) {
                if (std::abs(speed[i]) < 0.1) speed[i] = 0.0;
                speed[i] = std::clamp(speed[i] * options_.velocity_scale[i],
                                      options_.velocity_limits[2 * i],
                                      options_.velocity_limits[2 * i + 1]);
            }
        }
        walk_->set_velocity(speed[0], speed[1], speed[2]);
    }
    if (command) handle_command(*command);
}

void Application::update() {
    if (worker_.valid() &&
        worker_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        try {
            worker_.get();
            if (states_.Current() == worker_state_) states_.Trigger(worker_success_);
        } catch (const std::exception& e) {
            std::cerr << "operation failed: " << e.what() << std::endl;
            if (states_.Current() == worker_state_) states_.Trigger(Event::Failure);
        }
    }
    if (fault_stop_pending_ && !worker_.valid()) {
        fault_stop_pending_ = false;
        start_fault_stop_worker();
    }
    if (stand_task_ && stand_task_->done()) {
        const auto res = stand_task_->wait();
        if (res.success) {
            if (states_.Current() == State::StandingUp) states_.Trigger(Event::Stood);
        } else {
            std::cerr << "stand failed: " << res.message << std::endl;
            if (states_.Current() == State::StandingUp) states_.Trigger(Event::Failure);
        }
        stand_task_.reset();
    }

    const auto status = robot_.status();
    const auto mode = status.motor.mode;
    const auto state = states_.Current();
    const bool stopping = worker_.valid() && worker_state_ == State::Disabling;
    const auto local_stop = (mode == MotorMode::Disabled || mode == MotorMode::PoweredOff)
                                ? status.motor.local_override
                                : LocalOverride::None;
    const bool new_stop = (local_stop != LocalOverride::None) && (local_stop != observed_local_stop_);
    observed_local_stop_ = local_stop;

    if (!stopping && status.motor.local_override != LocalOverride::None &&
        (mode == MotorMode::Disabled || mode == MotorMode::PoweredOff)) {
        if (new_stop) {
            if (stand_task_) {
                stand_task_->cancel();
                stand_task_.reset();
            }
            if (walk_ && state == State::Walking) walk_->stop();
            if (state != (mode == MotorMode::PoweredOff ? State::PoweredOff : State::Disabled)) {
                robot_.stop_control();
                states_.Trigger(mode == MotorMode::PoweredOff ? Event::ObservedOff : Event::ObservedDisabled);
            }
        }
    } else if (!stopping &&
               (state == State::Walking || state == State::Standing || state == State::Enabled) &&
               (mode == MotorMode::Disabled || mode == MotorMode::PoweredOff || mode == MotorMode::Fault)) {
        if (walk_) walk_->stop();
        robot_.stop_control();
        states_.Trigger(mode == MotorMode::PoweredOff
                            ? Event::ObservedOff
                            : (mode == MotorMode::Fault || status.motor.local_override == LocalOverride::None
                                   ? Event::Failure
                                   : Event::ObservedDisabled));
    } else if (!worker_.valid() && !stand_task_ && state == State::Disabled &&
               mode == MotorMode::PoweredOff) {
        states_.Trigger(Event::ObservedOff);
    } else if (!worker_.valid() && !stand_task_ && state == State::PoweredOff &&
               mode == MotorMode::Disabled) {
        states_.Trigger(Event::ObservedDisabled);
    }

    handle_joystick(robot_.feedback().joy, new_stop || mode == MotorMode::Fault);

    if (states_.Current() == State::Walking) {
        try {
            robot_.rethrow_if_failed();
        } catch (const std::exception& e) {
            std::cerr << "model failed: " << e.what() << std::endl;
            request_fault_stop();
        }
    }
}

void Application::shutdown() {
    if (closed_) return;
    closed_ = true;
    if (stand_task_) {
        stand_task_->cancel();
        stand_task_.reset();
    }
    if (walk_) walk_->stop();
    robot_.stop_control();
    if (worker_.valid()) worker_.wait();
    const auto s = robot_.status().motor;
    if (sdk::motor_active(s.mode)) {
        robot_.disable_motors();
    }
}

void Application::run(RunContext& context) {
    context.limit(options_.duration);
    Rate timer(50);
    while (context.running() && timer.WaitNext()) {
        if (context.running()) update();
    }
    shutdown();
}

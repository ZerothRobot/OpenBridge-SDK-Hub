#pragma once
#include "deploy_app/walk_model.hpp"
#include "open_bridge/sdk.hpp"
#include "options.hpp"
#include "run_context.hpp"
#include "vexis/utils/state_machine.h"
#include <future>
#include <optional>

// Minimal replaceable user application; safety protection and kinematics stay in the SDK.
class Application {
public:
    Application(open_bridge::sdk::Robot& robot, const AppOptions& options);
    ~Application();

    void run(RunContext& context);

private:
    enum class State {
        Disabled, Enabling, Enabled, StandingUp, Standing, Walking,
        Disabling, PoweredOff, Fault
    };
    enum class Event {
        Enable, Enabled, Stand, Stood, Walk, Disable, Failure, ObservedDisabled, ObservedOff
    };
    enum class JoyCommand { Enable = 1, Stand = 2, Walk = 3 };

    static const char* name(State s);
    void handle_command(JoyCommand command);
    void handle_joystick(const open_bridge::sdk::JoyData& joy, bool initial_event);
    void update();
    void request_fault_stop();
    void start_fault_stop_worker();
    void shutdown();

    open_bridge::sdk::Robot& robot_;
    AppOptions options_;
    std::shared_ptr<open_bridge::deploy_app::WalkModel> walk_;
    Vexis::StateMachine<State, Event> states_{State::Disabled};

    // Single serialized async RPC worker (Enable / Disable)
    // plus cancellable SDK MotionTask for Stand — eliminates concurrent robot_ races.
    std::future<void> worker_;
    State worker_state_{State::Disabled};
    Event worker_success_{Event::Enabled};
    bool fault_stop_pending_{};
    std::optional<open_bridge::sdk::MotionTask> stand_task_;

    bool connected_{};
    bool x_{}, a_{}, b_{};
    bool closed_{};
    open_bridge::sdk::LocalOverride observed_local_stop_{open_bridge::sdk::LocalOverride::None};
};

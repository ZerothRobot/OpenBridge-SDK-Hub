#include "open_bridge/robot_client.hpp"

#include "detail/battery.hpp"
#include "open_bridge_comms/robot_node.hpp"

#include <atomic>
#include <cmath>
#include <stdexcept>

namespace open_bridge::sdk {
namespace {

using Clock = std::chrono::steady_clock;

enum class RobotCommand : std::int32_t {
    Disable = 0,
    Enable = 1,
    Stand = 2,
    Walk = 3,
    PowerOff = 4,
    PowerOn = 5,
    Mengguwu = 6,
    Backflip = 7,
    Breaking = 8,
    Stride = 9,
};

comms::robot::Node make_node(const RobotClientOptions& options) {
    if (options.rpc_timeout <= std::chrono::milliseconds::zero()) {
        throw std::invalid_argument("RobotClient RPC timeout must be positive");
    }
    auto node = comms::robot::InitClient({options.topic_namespace, true, options.interfaces});
    if (!node.Ok()) throw std::runtime_error(node.LastError());
    return node;
}

template<class Enum, class Subscriber>
std::optional<Enum> read_status(Subscriber& subscriber, const std::atomic<std::int32_t>& latest,
                                Enum last_known) {
    const auto value = latest.load();
    if (value < 0 || value > static_cast<std::int32_t>(last_known) ||
        subscriber.GetMatchedCount() <= 0) {
        return std::nullopt;
    }
    return static_cast<Enum>(value);
}

}  // namespace

struct RobotClient::Impl {
    explicit Impl(const RobotClientOptions& options)
        : node(make_node(options)),
          timeout(options.rpc_timeout),
          battery(node),
          command(node.channels.publisher.RobotCommand()),
          velocity_command(node.channels.publisher.CmdVel()),
          state(node.channels.subscriber.RobotState([this](const comms::RobotState& message) {
              latest_state.store(message.data);
          })),
          strategy(node.channels.subscriber.StrategyStatus([this](const comms::StrategyStatus& message) {
              latest_strategy.store(message.data);
          })),
          teleop(node.channels.subscriber.VrTeleopState([this](const comms::VrTeleopState& message) {
              latest_teleop.store(message.data);
          })),
          velocity_status(node.channels.subscriber.VelocitySource([this](const comms::VelocitySource& message) {
              latest_velocity_source.store(message.data);
          })),
          start(node.services.client.StartControl()),
          stop(node.services.client.StopControl()),
          reset(node.services.client.ResetJoints()) {
        for (const auto* service : {&start, &stop, &reset}) {
            if (!service->Ok()) throw std::runtime_error(service->LastError());
        }
        if (!command.Ok()) throw std::runtime_error(command.LastError());
        if (!velocity_command.Ok()) throw std::runtime_error(velocity_command.LastError());
        if (!state.Ok()) throw std::runtime_error(state.LastError());
        if (!strategy.Ok()) throw std::runtime_error(strategy.LastError());
        if (!teleop.Ok()) throw std::runtime_error(teleop.LastError());
        if (!velocity_status.Ok()) throw std::runtime_error(velocity_status.LastError());
    }

    bool send(RobotCommand request) {
        comms::RobotCommand message;
        message.data = static_cast<std::int32_t>(request);
        return command.GetMatchedCount() > 0 && command.Write(message);
    }

    ActionResult call(comms::ServiceClient<DDSServiceStdTrigger>& service) const {
        const auto deadline = Clock::now() + timeout;
        if (!service.WaitForServer(timeout)) return {false, service.LastError()};
        const auto remaining = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        if (remaining <= std::chrono::milliseconds::zero()) {
            return {false, "RobotClient service deadline expired"};
        }
        const auto response = service.Call(comms::TriggerRequest{}, remaining);
        if (!response) return {false, service.LastError()};
        return {response->success, response->message};
    }

    comms::robot::Node node;
    const std::chrono::milliseconds timeout;
    internal::BatteryMonitor battery;
    std::atomic<std::int32_t> latest_state{-1};
    std::atomic<std::int32_t> latest_strategy{-1};
    std::atomic<std::int32_t> latest_teleop{-1};
    std::atomic<std::int32_t> latest_velocity_source{-1};
    comms::ChannelPublisher<comms::DDSChannelRobotCommand> command;
    comms::ChannelPublisher<comms::DDSChannelCmdVel> velocity_command;
    comms::ChannelSubscriber<comms::DDSChannelRobotState> state;
    comms::ChannelSubscriber<comms::DDSChannelStrategyStatus> strategy;
    comms::ChannelSubscriber<comms::DDSChannelVrTeleopState> teleop;
    comms::ChannelSubscriber<comms::DDSChannelVelocitySource> velocity_status;
    comms::ServiceClient<DDSServiceStdTrigger> start;
    comms::ServiceClient<DDSServiceStdTrigger> stop;
    comms::ServiceClient<DDSServiceStdTrigger> reset;
};

RobotClient::RobotClient(const RobotClientOptions& options)
    : impl_(std::make_unique<Impl>(options)) {}

RobotClient::~RobotClient() = default;

bool RobotClient::power_on() { return impl_->send(RobotCommand::PowerOn); }
bool RobotClient::power_off() { return impl_->send(RobotCommand::PowerOff); }
bool RobotClient::enable_motors() { return impl_->send(RobotCommand::Enable); }
bool RobotClient::disable_motors() { return impl_->send(RobotCommand::Disable); }
bool RobotClient::stand() { return impl_->send(RobotCommand::Stand); }
bool RobotClient::walk() { return impl_->send(RobotCommand::Walk); }
bool RobotClient::stride() { return impl_->send(RobotCommand::Stride); }
bool RobotClient::mengguwu() { return impl_->send(RobotCommand::Mengguwu); }
bool RobotClient::backflip() { return impl_->send(RobotCommand::Backflip); }
bool RobotClient::breaking() { return impl_->send(RobotCommand::Breaking); }

bool RobotClient::set_velocity(double vx, double vy, double vyaw) {
    if (!std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(vyaw)) return false;
    comms::Twist message;
    message.linear.x = vx;
    message.linear.y = vy;
    message.angular.z = vyaw;
    return impl_->velocity_command.GetMatchedCount() > 0 && impl_->velocity_command.Write(message);
}

bool RobotClient::stop_velocity() { return set_velocity(0.0, 0.0, 0.0); }

std::optional<RobotState> RobotClient::robot_state() const {
    if (impl_->state.GetMatchedCount() <= 0) return std::nullopt;
    const auto value = impl_->latest_state.load();
    if (value == static_cast<std::int32_t>(RobotState::PreRun)) return RobotState::PreRun;
    return read_status(impl_->state, impl_->latest_state, RobotState::PoweringOff);
}

std::optional<RobotStrategy> RobotClient::strategy_status() const {
    return read_status(impl_->strategy, impl_->latest_strategy, RobotStrategy::VrTeleop);
}

std::optional<VrTeleopState> RobotClient::vr_teleop_state() const {
    return read_status(impl_->teleop, impl_->latest_teleop, VrTeleopState::Returning);
}

std::optional<VelocitySource> RobotClient::velocity_source() const {
    return read_status(impl_->velocity_status, impl_->latest_velocity_source, VelocitySource::JoystickLatched);
}

std::optional<BatteryState> RobotClient::battery_state() const { return impl_->battery.latest(); }

ActionResult RobotClient::start_control() { return impl_->call(impl_->start); }
ActionResult RobotClient::stop_control() { return impl_->call(impl_->stop); }
ActionResult RobotClient::reset_joints() { return impl_->call(impl_->reset); }

}  // namespace open_bridge::sdk

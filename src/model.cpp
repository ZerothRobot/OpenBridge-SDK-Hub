#include "open_bridge/model.hpp"
#include "detail/events.hpp"
#include "open_bridge/internal/model_runner.hpp"
#include "detail/robot_bridge.hpp"
#include "detail/runtime.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <thread>

namespace open_bridge::sdk {

struct Model::Impl {
    Impl(const internal::RobotBridge::ImplPtr& owner, std::unique_ptr<internal::ModelRunner> executor,
         double hz, AnkleSpace space)
        : robot(owner), runner(std::move(executor)), ankle_space(space), trained_hz(hz),
          source(open_bridge::new_id()) {
        if (!runner) throw std::invalid_argument("model runner is required");
        if (space != AnkleSpace::Joint && space != AnkleSpace::Motor)
            throw std::invalid_argument("invalid model ankle space");
        for (const auto& info : runner->Inputs()) inputs.push_back({info.name, info.shape});
        for (const auto& info : runner->Outputs()) outputs.push_back({info.name, info.shape});
    }

    internal::RobotBridge::ImplWeakPtr robot;
    std::unique_ptr<internal::ModelRunner> runner;
    const AnkleSpace ankle_space;
    std::vector<Model::TensorDesc> inputs;
    std::vector<Model::TensorDesc> outputs;
    std::mutex thread_mutex;
    std::thread thread;
    internal::Wakeup stop_wakeup;
    std::atomic<bool> stopping{true};
    std::atomic<std::uint64_t> completed{0};
    std::atomic<std::int64_t> last_started_ns{0};
    std::atomic<std::int64_t> last_completed_ns{0};
    std::atomic<std::int64_t> last_duration_ns{0};
    double trained_hz{0.0};
    std::uint64_t step_index{0};
    std::uint64_t source{};
    std::uint64_t sequence{0};
    mutable std::mutex error_mutex;
    std::exception_ptr error;
    std::optional<internal::InternalJointTarget> output;
};

Model::Model(Robot& robot, const std::string& model_path, double trained_hz)
    : Model(robot, model_path, trained_hz, AnkleSpace::Joint) {}

Model::Model(Robot& robot, const std::string& model_path, double trained_hz, AnkleSpace space)
    : Model(internal::make_onnx_runner(model_path), robot, trained_hz, space) {}

Model::Model(std::unique_ptr<internal::ModelRunner> runner, Robot& robot, double trained_hz)
    : Model(std::move(runner), robot, trained_hz, AnkleSpace::Joint) {}

Model::Model(std::unique_ptr<internal::ModelRunner> runner, Robot& robot, double trained_hz,
             AnkleSpace space)
    : impl_(std::make_unique<Impl>(internal::RobotBridge::impl(robot), std::move(runner), trained_hz, space)) {}

Model::~Model() { stop(); }

const RobotModel& Model::robot_model() const {
    auto robot = impl_->robot.lock();
    if (!robot) throw std::runtime_error("robot has been destroyed");
    return robot->config.model;
}

bool Model::first_step() const { return impl_->step_index == 0; }

std::size_t Model::TensorDesc::element_count() const {
    if (shape.empty()) return 1;
    std::size_t total = 1;
    for (std::int64_t dim : shape) {
        if (dim <= 0) return 0;
        const auto d = static_cast<std::size_t>(dim);
        if (total > std::numeric_limits<std::size_t>::max() / d) return 0;
        total *= d;
    }
    return total;
}

const std::map<std::string, std::string>& Model::model_metadata() const {
    return impl_->runner->Metadata();
}

const std::vector<Model::TensorDesc>& Model::input_tensors() const {
    return impl_->inputs;
}

const std::vector<Model::TensorDesc>& Model::output_tensors() const {
    return impl_->outputs;
}

void Model::run_once() {
    if (internal::RobotBridge::executing_model_ptr() == this) {
        throw std::logic_error("run_once cannot be called from its own model callback");
    }
    std::lock_guard<std::mutex> lock(impl_->thread_mutex);
    if (!impl_->stopping) {
        throw std::logic_error("run_once cannot be called while model is running");
    }
    if (impl_->thread.joinable()) impl_->thread.join();
    impl_->runner->Reset();
    impl_->runner->Run();
}

void Model::bind_input(const std::string& name, std::vector<float>& values,
                       const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(true, name, values.data(), values.size(), shape);
}
void Model::bind_input(const std::string& name, std::vector<double>& values,
                       const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(true, name, values.data(), values.size(), shape);
}
void Model::bind_input(const std::string& name, std::vector<std::int32_t>& values,
                       const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(true, name, values.data(), values.size(), shape);
}
void Model::bind_input(const std::string& name, std::vector<std::int64_t>& values,
                       const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(true, name, values.data(), values.size(), shape);
}

void Model::bind_output(const std::string& name, std::vector<float>& values,
                        const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(false, name, values.data(), values.size(), shape);
}
void Model::bind_output(const std::string& name, std::vector<double>& values,
                        const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(false, name, values.data(), values.size(), shape);
}
void Model::bind_output(const std::string& name, std::vector<std::int32_t>& values,
                        const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(false, name, values.data(), values.size(), shape);
}
void Model::bind_output(const std::string& name, std::vector<std::int64_t>& values,
                        const std::vector<std::int64_t>& shape) {
    impl_->runner->Bind(false, name, values.data(), values.size(), shape);
}

void Model::start(double hz) {
    start(hz, TargetInterpolation::None);
}

void Model::start(double hz, TargetInterpolation interpolation) {
    internal::RobotBridge::assert_outside_model_callback();
    if (!std::isfinite(hz) || hz <= 0.0 || 1e9 / hz < 1.0 ||
        1e9 / hz >= double(std::numeric_limits<std::int64_t>::max())) {
        throw std::invalid_argument("invalid inference frequency");
    }
    if (interpolation != TargetInterpolation::None && interpolation != TargetInterpolation::Hermite)
        throw std::invalid_argument("invalid target interpolation");
    const auto period_ns = interpolation == TargetInterpolation::Hermite ? std::llround(1e9 / hz) : 0;
    if (impl_->trained_hz > 0.0 && std::abs(hz - impl_->trained_hz) > 1e-6) {
        throw std::invalid_argument("model frequency differs from its trained frequency");
    }
    auto robot = impl_->robot.lock();
    if (!robot) throw std::runtime_error("robot has been destroyed");
    if (robot->closing) throw std::logic_error("robot is closing");
    if (!impl_->runner->Ready()) {
        throw std::runtime_error("bind every model input and output before start");
    }

    std::lock_guard<std::mutex> lock(impl_->thread_mutex);
    if (!impl_->stopping) throw std::logic_error("model is already running");
    if (impl_->thread.joinable()) impl_->thread.join();

    {
        std::lock_guard<std::mutex> err_lock(impl_->error_mutex);
        impl_->error = {};
    }
    impl_->runner->Reset();
    impl_->stopping = false;
    impl_->step_index = 0;
    impl_->last_started_ns = 0;
    impl_->last_completed_ns = 0;
    impl_->last_duration_ns = 0;
    impl_->stop_wakeup.consume();

    impl_->thread = std::thread([this, robot, hz, period_ns] {
        internal::RobotBridge::executing_model_ptr(this, true);
        try {
            if (robot->config.pin_control_thread) internal::bind_model_thread();
            internal::PeriodicTimer timer(hz);
            internal::PollSet poll({timer.fd(), impl_->stop_wakeup.fd()});
            while (!impl_->stopping && !robot->closing) {
                poll.wait();
                if (impl_->stopping || robot->closing) break;
                if (!timer.consume()) continue;
                auto& motion = robot->runtime.motion();
                const auto epoch = motion.target_epoch();
                const auto input = internal::RobotBridge::make_feedback(
                    motion.measurements(), robot->config, impl_->ankle_space);
                const auto captured_mono = open_bridge::monotonic_ns();
                impl_->output.reset();
                set_input(input);
                if (impl_->stopping) break;
                const auto begin = open_bridge::monotonic_ns();
                impl_->last_started_ns = begin;
                impl_->runner->Run();
                const auto end = open_bridge::monotonic_ns();
                impl_->last_completed_ns = end;
                impl_->last_duration_ns = end - begin;
                ++impl_->completed;
                if (impl_->stopping) break;
                set_output();
                ++impl_->step_index;
                if (impl_->stopping || epoch != motion.target_epoch()) continue;
                if (impl_->output) {
                    if (!motion.targets_enabled()) {
                        throw std::runtime_error("start_control is required for model motor output");
                    }
                    // Guard against sample_ns == 0 before first motor frame arrives.
                    const std::int64_t data_deadline =
                        input.motor.sample.sample_ns > 0
                            ? input.motor.sample.sample_ns +
                                  std::int64_t(std::min(robot->config.command_timeout,
                                                        robot->config.feedback_timeout) *
                                               1e9)
                            : 0;
                    const auto r = motion.set_target(*impl_->output, impl_->source, ++impl_->sequence,
                                                     captured_mono, data_deadline, period_ns);
                    if (!r.success) throw std::runtime_error(r.message);
                }
            }
        } catch (...) {
            if (!impl_->stopping) {
                std::lock_guard<std::mutex> guard(impl_->error_mutex);
                impl_->error = std::current_exception();
            }
        }
        robot->runtime.motion().cancel_source(impl_->source);
        impl_->stopping = true;
        internal::RobotBridge::notify_waiters(*robot);
        internal::RobotBridge::executing_model_ptr(nullptr, true);
    });
}

void Model::stop() {
    // A callback can stop itself while another thread is already joining it.
    const bool self = internal::RobotBridge::executing_model_ptr() == this;
    std::unique_lock<std::mutex> lock(impl_->thread_mutex, std::defer_lock);
    if (!self) lock.lock();
    const bool running = !impl_->stopping.exchange(true);
    impl_->stop_wakeup.notify();
    if (auto robot = impl_->robot.lock()) {
        robot->runtime.motion().cancel_source(impl_->source);
    }
    if (running) impl_->runner->RequestStop();
    if (!self && impl_->thread.joinable()) impl_->thread.join();
}

Model::Statistics Model::statistics() const {
    return {impl_->completed.load(), impl_->last_started_ns.load(),
            impl_->last_completed_ns.load(), impl_->last_duration_ns.load()};
}

void Model::rethrow_if_failed() const {
    std::lock_guard<std::mutex> lock(impl_->error_mutex);
    if (impl_->error) std::rethrow_exception(impl_->error);
}

void Model::update_target(const JointVector& position) {
    auto robot = impl_->robot.lock();
    if (!robot) throw std::runtime_error("robot has been destroyed");
    JointTarget t;
    t.position = position;
    update_target(t);
}

void Model::update_target(const JointTarget& value) {
    if (internal::RobotBridge::executing_model_ptr() != this) {
        throw std::logic_error("update_target belongs inside set_output()");
    }
    if (impl_->output) throw std::logic_error("one physical target per inference step");
    auto robot = impl_->robot.lock();
    if (!robot) throw std::runtime_error("robot has been destroyed");
    impl_->output = internal::RobotBridge::make_internal_target(value, robot->config, impl_->ankle_space);
}

}  // namespace open_bridge::sdk

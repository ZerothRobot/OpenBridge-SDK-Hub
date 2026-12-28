#include "open_bridge/sdk.hpp"
#include "detail/robot_bridge.hpp"
#include "detail/runtime.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <limits>
#include <stdexcept>

namespace open_bridge::sdk {
namespace {

thread_local void* tls_executing_model = nullptr;

SampleInfo make_sample_info(const open_bridge::Header& h, std::int64_t now, double timeout,
                            bool available = true) {
    return {h.stamp_ns, h.monotonic_ns, available && h.monotonic_ns > 0,
            available && open_bridge::fresh(h.monotonic_ns, now, timeout)};
}

internal::MotionConfig bind_layout(internal::MotionConfig config, RobotModel model) {
    config.bind_model(std::move(model));
    if (!config.urdf.empty()) {
        if (!config.self_collision_check) {
            // A limb URDF needs only the active joint layout, no full-body collision assets.
            Kinematics::from_urdf_file(config.urdf).bind(config.model);
        } else if (config.transport != internal::Transport::Shm) {
            // Validate before enabling. Standard mode must still serve diagnostics
            // when an asset is damaged and will reject the reset at planning time.
            (void)internal::PosePlanner(config.model, config.urdf);
        }
    }
    return config;
}

void check_reply(const internal::Reply& reply) {
    if (!reply.success) throw std::runtime_error(reply.message);
}

void copy_optional_vector(const JointVector& src, const char* field, std::size_t n,
                          internal::FixedAxisArray& dst, const JointVector* fallback = nullptr) {
    if (src.empty()) {
        if (fallback) std::copy_n(fallback->begin(), n, dst.begin());
        return;
    }
    if (src.size() != n) {
        throw std::invalid_argument(std::string(field) + " size (" +
                                    std::to_string(src.size()) + ") != active joint count (" +
                                    std::to_string(n) + ")");
    }
    std::copy_n(src.begin(), n, dst.begin());
}

// The logical L/R pair occupies the pitch/roll slots on both legs. The actual
// driver slot order is supplied by the bound layout and differs between legs.
template <class F>
void for_ankle_motors(const RobotModel& model, F apply) {
    for (const auto& ankle : model.ankles()) {
        apply(ankle.pitch_index, ankle.left_motor_index);
        apply(ankle.roll_index, ankle.right_motor_index);
    }
}

template <class Target>
void submit_target(const internal::RobotBridge::ImplPtr& impl, const Target& value) {
    internal::RobotBridge::assert_outside_model_callback();
    std::uint64_t seq{};
    {
        std::lock_guard<std::mutex> lock(impl->lifecycle_mutex);
        seq = ++impl->sequence;
    }
    if (!impl->runtime.motion().targets_enabled()) {
        throw std::runtime_error("call start_control before update_target");
    }
    check_reply(impl->runtime.motion().set_target(
        internal::RobotBridge::make_internal_target(value, impl->config), impl->source, seq,
        open_bridge::monotonic_ns()));
}

}  // namespace

Robot::Impl::Impl(const internal::MotionConfig& c, std::shared_ptr<comms::robot::Node> process_node)
    : node(std::move(process_node)), layout(comms::detail::RobotIo(*node), c.ankle_limits),
      config(bind_layout(c, layout.initial_model())), battery(*node),
      runtime(config, comms::detail::RobotIo(*node), layout),
      source(open_bridge::new_id()) {}

Robot::Impl::~Impl() = default;

namespace internal {

Feedback RobotBridge::make_feedback(const Measurements& input, const MotionConfig& config,
                                    AnkleSpace space) {
    const auto now = open_bridge::monotonic_ns();
    const double timeout = config.feedback_timeout;
    const std::size_t m_count =
        std::min<std::size_t>(input.motor.motor_count, open_bridge::kMaxMotors);
    const std::size_t j_count = config.joint_count();

    Feedback out{};
    out.motor.count = static_cast<std::uint32_t>(m_count);
    out.motor.position.assign(input.motor.position.begin(), input.motor.position.begin() + m_count);
    out.motor.velocity.assign(input.motor.velocity.begin(), input.motor.velocity.begin() + m_count);
    out.motor.effort.assign(input.motor.effort.begin(), input.motor.effort.begin() + m_count);
    out.motor.sample = make_sample_info(input.motor.header, now, timeout, input.motor.feedback_valid);
    out.motor.sample.fresh = motor_feedback_fresh(input.motor, now, timeout);
    if (m_count > 0) {
        out.motor.sample.sample_ns = *std::min_element(
            input.motor.sample_ns.begin(), input.motor.sample_ns.begin() + m_count);
    }

    out.joints.position.assign(input.joints.position.begin(), input.joints.position.begin() + j_count);
    out.joints.velocity.assign(input.joints.velocity.begin(), input.joints.velocity.begin() + j_count);
    out.joints.effort.assign(input.joints.effort.begin(), input.joints.effort.begin() + j_count);
    out.joints.sample = make_sample_info(input.joints.header, now, timeout, input.mapping_valid);
    out.joints.sample.fresh = out.joints.sample.fresh && out.motor.sample.fresh;
    if (space == AnkleSpace::Motor) {
        // Use the same direction-corrected sample as the FK and safety checks.
        for_ankle_motors(config.model, [&](std::size_t slot, std::size_t axis) {
            out.joints.position[slot] = input.joints.motor_position[axis];
            out.joints.velocity[slot] = input.joints.motor_velocity[axis];
            out.joints.effort[slot] = input.joints.motor_effort[axis];
        });
    }

    out.imu = {input.imu.orientation, input.imu.angular_velocity, input.imu.linear_acceleration,
               make_sample_info(input.imu.header, now, timeout)};
    out.joy = input.joy;
    return out;
}

InternalJointTarget RobotBridge::make_internal_target(const JointTarget& t,
                                                      const MotionConfig& config, AnkleSpace space) {
    const std::size_t n = config.joint_count();
    if (t.position.size() != n) {
        throw std::invalid_argument("JointTarget.position size (" +
                                    std::to_string(t.position.size()) +
                                    ") != active joint count (" + std::to_string(n) + ")");
    }
    InternalJointTarget out{};
    out.has_target = 1;
    out.joint_count = static_cast<std::uint32_t>(n);
    std::copy_n(t.position.begin(), n, out.position.begin());
    copy_optional_vector(t.velocity, "JointTarget.velocity", n, out.velocity);
    copy_optional_vector(t.effort, "JointTarget.effort", n, out.effort);
    if (t.kp.empty() || t.kd.empty()) {
        if (const auto err = config.default_gains_error(); !err.empty()) {
            throw std::invalid_argument(err);
        }
    }
    copy_optional_vector(t.kp, "JointTarget.kp", n, out.kp, &config.default_kp);
    copy_optional_vector(t.kd, "JointTarget.kd", n, out.kd, &config.default_kd);
    out.ankle_space = space;
    if (space == AnkleSpace::Motor) {
        // Mini3 motor-space policy defaults, independent of the pitch/roll PD gains.
        constexpr JointGain ankle_motor_gain{50.0, 1.2};
        for_ankle_motors(config.model, [&](std::size_t slot, std::size_t axis) {
            out.position[axis] = t.position[slot];
            out.velocity[axis] = t.velocity.empty() ? 0.0 : t.velocity[slot];
            out.effort[axis] = t.effort.empty() ? 0.0 : t.effort[slot];
            out.kp[axis] = t.kp.empty() ? ankle_motor_gain.kp : t.kp[slot];
            out.kd[axis] = t.kd.empty() ? ankle_motor_gain.kd : t.kd[slot];
        });
    }
    return out;
}

InternalJointTarget RobotBridge::make_internal_target(const MotorTarget& t, const MotionConfig& config) {
    const auto n = config.joint_count();
    if (t.position.size() != n || t.kp.size() != n || t.kd.size() != n)
        throw std::invalid_argument("MotorTarget requires position, kp and kd for every motor");
    InternalJointTarget out{};
    out.ankle_space = AnkleSpace::Motor;
    out.has_target = 1;
    out.joint_count = static_cast<std::uint32_t>(n);
    copy_optional_vector(t.velocity, "MotorTarget.velocity", n, out.velocity);
    copy_optional_vector(t.effort, "MotorTarget.effort", n, out.effort);
    // Internal targets and feedback share direction-corrected coordinates.
    for (std::size_t i = 0; i < n; ++i) {
        const double sign = config.model.joint(i).sign;
        out.position[i] = t.position[i] * sign;
        out.velocity[i] *= sign;
        out.effort[i] *= sign;
        out.kp[i] = t.kp[i];
        out.kd[i] = t.kd[i];
    }
    return out;
}

void RobotBridge::notify_waiters(Robot::Impl& impl) {
    std::lock_guard<std::mutex> lock(impl.wait_mutex);
    impl.wait_cv.notify_all();
}

void RobotBridge::assert_outside_model_callback() {
    if (tls_executing_model != nullptr) {
        throw std::logic_error("perform lifecycle operations outside model callbacks");
    }
}

void* RobotBridge::executing_model_ptr(void* set, bool update) {
    if (update) tls_executing_model = set;
    return tls_executing_model;
}

}  // namespace internal

Robot::Robot(std::shared_ptr<Impl> impl) : impl_(std::move(impl)) {}

Robot::~Robot() {
    if (!impl_) return;
    std::vector<std::shared_ptr<ModelHandle>> retired;
    {
        std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
        impl_->closing = true;
        retired.swap(impl_->models);
    }
    for (const auto& model : retired) {
        if (model) model->stop();
    }
    internal::RobotBridge::notify_waiters(*impl_);
}

void Robot::adopt(const std::shared_ptr<ModelHandle>& model) {
    std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
    if (impl_->closing) throw std::logic_error("robot is closing");
    impl_->models.push_back(model);
}

const RobotModel& Robot::model() const { return impl_->config.model; }
MotorLayout Robot::query_motor_layout() const {
    internal::RobotBridge::assert_outside_model_callback();
    return impl_->layout.query();
}
std::size_t Robot::joint_count() const { return impl_->config.joint_count(); }
std::vector<std::string> Robot::joint_names() const { return impl_->config.model.joint_names(); }
const JointVector& Robot::stand_position() const { return impl_->config.stand_position; }
const JointVector& Robot::default_kp() const { return impl_->config.default_kp; }
const JointVector& Robot::default_kd() const { return impl_->config.default_kd; }

void Robot::set_motor_power(bool on) {
    internal::RobotBridge::assert_outside_model_callback();
    check_reply(impl_->runtime.motion().call(on ? internal::DriverOp::PowerOn
                                                : internal::DriverOp::PowerOff));
    impl_->runtime.synchronize();
}

void Robot::enable_motors() {
    internal::RobotBridge::assert_outside_model_callback();
    auto& motion = impl_->runtime.motion();
    const auto r = motion.call(internal::DriverOp::Enable);
    check_reply(r);
    if (!motion.wait_enabled_session(std::chrono::seconds(2))) {
        const auto snap = motion.snapshot();
        if (!snap.command_error.empty()) {
            throw std::runtime_error("enable failed: " + snap.command_error);
        }
        throw std::runtime_error("motion has not claimed the enabled session");
    }
    impl_->runtime.synchronize();
}

void Robot::disable_motors() {
    internal::RobotBridge::assert_outside_model_callback();
    impl_->runtime.control().stop(StopMode::Idle);
    const auto r = impl_->runtime.motion().call(internal::DriverOp::Disable);
    impl_->runtime.synchronize();
    check_reply(r);
}

std::optional<BatteryState> Robot::battery_state() const { return impl_->battery.latest(); }

Feedback Robot::feedback() const {
    return internal::RobotBridge::make_feedback(impl_->runtime.motion().measurements(),
                                                impl_->config);
}

bool Robot::wait_feedback(Feedback& feedback, std::chrono::milliseconds timeout) const {
    internal::Measurements sample;
    if (!impl_->runtime.motion().wait_feedback(sample, timeout)) return false;
    feedback = internal::RobotBridge::make_feedback(sample, impl_->config);
    return true;
}

DeviceStatus Robot::status() const { return impl_->runtime.motion().device_status(); }

Diagnostics Robot::diagnostics() const {
    const auto& motion = impl_->runtime.motion();
    const auto s = motion.snapshot();
    const auto [mode_str, msg_str] = impl_->runtime.control().status();
    const std::size_t m_count =
        std::min<std::size_t>(s.motor.motor_count, open_bridge::kMaxMotors);
    Diagnostics d{};
    d.control_mode = mode_str;
    d.control_message = msg_str;
    d.control_ticks = impl_->runtime.control_ticks();
    d.published_commands = motion.published_commands();
    d.last_publish_ns = motion.last_publish_ns();
    d.feedback_sequence = s.motor.feedback_sequence;
    d.imu_sequence = s.imu.header.sequence;
    d.motor_count = s.motor.motor_count;
    d.online_mask = s.motor.online_mask;
    d.feedback_mask = s.motor.feedback_mask;
    d.mapping_valid = s.mapping_valid;
    d.feedback_valid = s.motor.feedback_valid != 0;
    d.owns_session = motion.owns(s.motor);
    d.motor_sample_ns.assign(s.motor.sample_ns.begin(), s.motor.sample_ns.begin() + m_count);
    d.motor_errors.assign(s.motor.errors.begin(), s.motor.errors.begin() + m_count);
    return d;
}

void Robot::start_control(bool require_imu) {
    internal::RobotBridge::assert_outside_model_callback();
    impl_->runtime.synchronize();
    check_reply(impl_->runtime.control().start(require_imu));
}

void Robot::begin_handover(std::chrono::milliseconds duration) {
    internal::RobotBridge::assert_outside_model_callback();
    impl_->runtime.synchronize();
    check_reply(impl_->runtime.control().begin_handover(duration));
}

void Robot::stop_control(StopMode mode) {
    internal::RobotBridge::assert_outside_model_callback();
    check_reply(impl_->runtime.control().stop(mode));
}

static MotionTask start_pose(const internal::RobotBridge::ImplPtr& impl,
                             const JointVector& position, bool reset,
                             std::shared_ptr<internal::PosePlanner> path = {}) {
    internal::RobotBridge::assert_outside_model_callback();
    impl->runtime.synchronize();
    const auto task = impl->runtime.control().move_to_async(position, reset, path);
    // Keep the FK storage alive until the caller retires the task, off the control tick.
    return MotionTask(task->get_future().share(),
                      [owner = internal::RobotBridge::ImplWeakPtr(impl), task, path = std::move(path)] {
        if (auto impl = owner.lock()) impl->runtime.control().cancel(task);
    });
}

std::shared_ptr<internal::PosePlanner> internal::plan_reset(Robot& robot) {
    RobotBridge::assert_outside_model_callback();
    const auto& config = RobotBridge::impl(robot)->config;
    if (!config.self_collision_check) return {};
    // This runs on the requesting thread, never under the 500 Hz control lock.
    auto path = std::make_shared<PosePlanner>(config.model, config.urdf);
    const auto joints = robot.feedback().joints;
    if (!joints.sample.fresh) throw std::runtime_error("stand requires fresh joint feedback");
    if (auto why = path->plan(joints.position, config.stand_position, PosePlanner::Use::Stand))
        throw std::runtime_error(why);
    return path;
}

MotionTask internal::reset_with_path(Robot& robot, std::shared_ptr<PosePlanner> path) {
    if (!path && RobotBridge::impl(robot)->config.self_collision_check)
        throw std::logic_error("configured reset requires a checked path");
    return start_pose(RobotBridge::impl(robot), robot.stand_position(), true, std::move(path));
}

MotionTask Robot::reset_joints_async() {
    internal::RobotBridge::assert_outside_model_callback();
    std::shared_ptr<internal::PosePlanner> path;
    try {
        path = internal::plan_reset(*this);
    } catch (const std::exception& error) {
        std::promise<ActionResult> failure;
        failure.set_value({false, error.what()});
        return MotionTask(failure.get_future().share(), {});
    }
    return internal::reset_with_path(*this, std::move(path));
}

MotionTask Robot::move_to_async(const JointVector& position) {
    return start_pose(impl_, position, false);
}

void Robot::reset_joints() {
    const auto r = reset_joints_async().wait();
    if (!r.success) throw std::runtime_error(r.message);
}

void Robot::move_to(const JointVector& position) {
    const auto r = move_to_async(position).wait();
    if (!r.success) throw std::runtime_error(r.message);
}

void Robot::update_target(const JointVector& position) {
    JointTarget t;
    t.position = position;
    update_target(t);
}

void Robot::update_target(const JointTarget& value) {
    submit_target(impl_, value);
}

void Robot::update_motor_target(const MotorTarget& value) {
    submit_target(impl_, value);
}

std::uint32_t Robot::read_motor_parameter(std::uint32_t motor, std::uint32_t address) {
    internal::RobotBridge::assert_outside_model_callback();
    const auto r = impl_->runtime.motion().call(internal::DriverOp::ReadParameter, motor, address);
    check_reply(r);
    if (!r.parameter_valid) throw std::runtime_error("parameter reply has no value");
    return r.parameter_value;
}

void Robot::write_motor_parameter(std::uint32_t motor, std::uint32_t address, std::uint32_t value) {
    internal::RobotBridge::assert_outside_model_callback();
    check_reply(
        impl_->runtime.motion().call(internal::DriverOp::WriteParameter, motor, address, value));
}

void Robot::on_joy(JoyCallback callback) {
    impl_->runtime.motion().observe_joy(std::move(callback));
}

void Robot::on_status(StatusCallback callback) {
    impl_->runtime.motion().observe_status(std::move(callback));
}

void Robot::trip_safety(const std::string& reason) {
    impl_->runtime.motion().protect(reason);
}

void Robot::rethrow_if_failed() const {
    impl_->runtime.rethrow_if_failed();
    std::vector<std::shared_ptr<ModelHandle>> models_copy;
    {
        std::lock_guard<std::mutex> lock(impl_->lifecycle_mutex);
        models_copy = impl_->models;
    }
    for (const auto& model : models_copy) {
        if (model) model->rethrow_if_failed();
    }
}

void Robot::wait(double seconds) {
    internal::RobotBridge::assert_outside_model_callback();
    if (!std::isfinite(seconds) || seconds < 0.0 ||
        seconds >= double(std::numeric_limits<std::int64_t>::max()) / 1e9) {
        throw std::invalid_argument("invalid wait duration");
    }
    internal::WaitSignals signals;
    const auto end =
        seconds > 0.0 ? open_bridge::monotonic_ns() + std::int64_t(seconds * 1e9) : 0;
    while (!signals.stopped() && (!end || open_bridge::monotonic_ns() < end) && !impl_->closing) {
        rethrow_if_failed();
        std::unique_lock<std::mutex> lock(impl_->wait_mutex);
        impl_->wait_cv.wait_for(lock, std::chrono::milliseconds(10));
    }
}

std::string resolve_model_path(const std::string& configured_path,
                               const std::string& fallback_models_dir) {
    namespace fs = std::filesystem;
    const fs::path p(configured_path);
    if (p.is_absolute()) return p.string();
    std::error_code ec;
    const auto exe = fs::read_symlink("/proc/self/exe", ec);
    if (!ec) {
        const auto installed = exe.parent_path().parent_path() / "models" / p;
        if (fs::exists(installed, ec)) return installed.string();
    }
    if (!fallback_models_dir.empty()) {
        const auto fb = fs::path(fallback_models_dir) / p;
        if (fs::exists(fb, ec)) return fb.string();
    }
    return configured_path;
}

}  // namespace open_bridge::sdk

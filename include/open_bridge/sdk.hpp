#pragma once
#include "open_bridge/robot_model.hpp"
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

namespace open_bridge::sdk {

// Pure SDK value types: zero Vexis, FastDDS, open_bridge_comms, Eigen, or ONNX header exposure.
enum class Mode { Development, RemoteDevelopment };
// Model ankle slots: pitch/roll angles, or direction-corrected L/R motor angles.
enum class AnkleSpace { Joint, Motor };
enum class StopMode {
    Idle = 0,  // Withdraw targets without disabling the motors.
    Hold = 1,
    Damping = Idle,  // Legacy name.
};

inline constexpr std::uint32_t kPreRunState = 99;

enum class MotorMode : std::uint32_t {
    Disabled = 0,
    Enabled = 1,
    Resetting = 2,
    Holding = 3,
    Controlling = 4,
    Fault = 5,
    Enabling = 6,
    PoweredOff = 7,
    PoweringOn = 8,
    PoweringOff = 9,
    Disabling = 10,
    PreRun = kPreRunState
};

enum class PowerState : std::uint32_t { Unknown = 0, Off = 1, On = 2 };
enum class LocalOverride : std::uint32_t { None = 0, Disable = 1, PowerOff = 2 };
enum class MotorFault : std::uint32_t {
    None = 0,
    Hardware = 1,
    Offline = 2,
    HeartbeatTimeout = 3,
    InvalidCommand = 4
};
enum class ImuDriverState : std::uint32_t {
    Starting = 0,
    Ready = 1,
    Timeout = 2,
    Fault = 3,
    Stopped = 4,
    Calibrating = 5,
    PreRun = kPreRunState
};
enum class JoyDriverState : std::uint32_t {
    Disconnected = 0,
    Connected = 1,
    Fault = 2,
    PreRun = kPreRunState
};

inline constexpr bool motor_active(MotorMode mode) {
    return mode == MotorMode::Enabling || mode == MotorMode::Enabled ||
           mode == MotorMode::Controlling || mode == MotorMode::Holding ||
           mode == MotorMode::Resetting;
}

// stamp_ns: source Unix time; sample_ns: freshness projected onto this host's steady clock.
struct SampleInfo {
    std::int64_t stamp_ns{}, sample_ns{};
    bool received{}, fresh{};
};

struct AxisData {
    JointVector position, velocity, effort;  // Length equals RobotModel::joint_count().
    SampleInfo sample;
};

struct MotorAxisData {
    std::uint32_t count{};
    JointVector position, velocity, effort;  // Length equals count.
    SampleInfo sample;
};

struct ImuData {
    std::array<double, 4> orientation{};  // w, x, y, z
    std::array<double, 3> angular_velocity{}, linear_acceleration{};
    SampleInfo sample;
};

struct JoyData {
    std::array<float, 16> axes{};
    std::array<std::int32_t, 32> buttons{};
    std::uint32_t axis_count{}, button_count{};
    bool connected{};
    std::int64_t sample_ns{};
};

// sensor_msgs/msg/BatteryState units. Unavailable measurements may be NaN.
struct BatteryState {
    std::int64_t stamp_ns{};  // Source Unix time in nanoseconds.
    std::string frame_id;
    float voltage{};      // V
    float temperature{};  // degrees Celsius
    float current{};      // A, signed as reported by the BMS
    float charge{}, capacity{}, design_capacity{};  // Ah
    float percentage{};   // 0..1
    std::uint8_t power_supply_status{}, power_supply_health{}, power_supply_technology{};
    bool present{};
    std::vector<float> cell_voltage, cell_temperature;  // V and degrees Celsius
    std::string location, serial_number;
};

struct Feedback {
    MotorAxisData motor;
    AxisData joints;
    ImuData imu;
    JoyData joy;
};

struct JointTarget {
    JointVector position;  // Required, length N.
    JointVector velocity;  // Empty means all zeros; otherwise length N.
    JointVector effort;    // Empty means all zeros; otherwise length N.
    JointVector kp;        // Empty means configured default_kp; otherwise length N.
    JointVector kd;        // Empty means configured default_kd; otherwise length N.
};

// All axes in feedback().motor order and raw encoder directions, including non-ankle axes.
struct MotorTarget {
    JointVector position;          // Required, length N (rad).
    JointVector velocity, effort;   // Empty means zero, otherwise length N.
    JointVector kp, kd;            // Explicit motor gains, both length N.
};

struct MotorStatus {
    std::uint64_t boot_id{};
    std::uint64_t owner_session{};
    std::uint64_t activation_id{};
    std::uint32_t motor_count{};
    MotorMode mode{MotorMode::Disabled};
    PowerState power{PowerState::Unknown};
    LocalOverride local_override{LocalOverride::None};
    MotorFault fault{MotorFault::None};
    std::uint32_t online_mask{};
    std::uint32_t feedback_mask{};
    std::vector<std::uint32_t> errors;
    std::string message;
};

struct ImuStatus {
    std::uint64_t boot_id{};
    ImuDriverState state{ImuDriverState::Starting};
    std::uint32_t fault{};
    std::uint64_t valid_frames{}, invalid_frames{}, timeouts{};
    std::string message;
};

struct JoyStatus {
    std::uint64_t boot_id{};
    JoyDriverState state{JoyDriverState::Disconnected};
    std::uint32_t fault{};
    std::string message;
};

struct MotionStatus {
    bool fault{};            // Latched by common Layer-01 safety protection.
    bool driver_fault{};     // Fault originated from a motor-driver fault.
    bool targets_enabled{};  // Target execution gate only.
    std::string message;
};

struct DeviceStatus {
    MotorStatus motor;
    ImuStatus imu;
    JoyStatus joy;
    MotionStatus motion;
};

struct Diagnostics {
    std::string control_mode;
    std::string control_message;
    std::uint64_t control_ticks{};
    std::uint64_t published_commands{};
    std::int64_t last_publish_ns{};
    std::uint64_t feedback_sequence{};
    std::uint64_t imu_sequence{};
    std::uint32_t motor_count{};
    std::uint32_t online_mask{};
    std::uint32_t feedback_mask{};
    bool mapping_valid{};
    bool feedback_valid{};
    bool owns_session{};
    std::vector<std::int64_t> motor_sample_ns;
    std::vector<std::uint32_t> motor_errors;
};

struct ActionResult {
    bool success{};
    std::string message;
};

// Cancellable handle returned by reset_joints_async() / move_to_async().
class MotionTask {
public:
    MotionTask() = default;
    MotionTask(std::shared_future<ActionResult> future, std::function<void()> cancel_fn)
        : future_(std::move(future)), cancel_(std::move(cancel_fn)) {}

    bool valid() const noexcept { return future_.valid(); }
    bool done() const {
        return !future_.valid() ||
               future_.wait_for(std::chrono::seconds(0)) == std::future_status::ready;
    }
    ActionResult wait() const {
        return future_.valid() ? future_.get() : ActionResult{false, "empty motion task"};
    }
    void cancel() {
        if (cancel_) cancel_();
    }

private:
    std::shared_future<ActionResult> future_;
    std::function<void()> cancel_;
};

struct Options {
    std::string topic_namespace;
    std::string config;
    std::vector<std::string> interfaces;  // Empty uses config [dds].interfaces.
    Mode mode{Mode::Development};
    bool enable_process_lock{false};      // Opt-in single-instance host lock.
};

// Base lifecycle handle for models adopted by Robot (decouples core SDK from ONNX).
class ModelHandle {
public:
    virtual ~ModelHandle() = default;
    virtual void stop() = 0;
    virtual void rethrow_if_failed() const = 0;
};

namespace internal {
struct RobotBridge;
}

class Robot {
public:
    explicit Robot(const Options& options);
    ~Robot();
    Robot(const Robot&) = delete;
    Robot& operator=(const Robot&) = delete;

    // Topology bound to this Robot at initialization, in motor driver slot order.
    const RobotModel& model() const;
    // Fetch a fresh snapshot from the driver. The active control mapping stays bound to this Robot.
    MotorLayout query_motor_layout() const;
    std::size_t joint_count() const;
    std::vector<std::string> joint_names() const;
    const JointVector& stand_position() const;
    const JointVector& default_kp() const;
    const JointVector& default_kd() const;

    // Hardware lifecycle
    void set_motor_power(bool on);  // Power on leaves motors disabled.
    void enable_motors();           // Selects MIT mode; does not start a model.
    void disable_motors();

    // Data & status snapshots (Layers 01-02)
    DeviceStatus status() const;
    // Empty if no fresh battery report is available or the publisher is offline.
    std::optional<BatteryState> battery_state() const;
    Feedback feedback() const;
    // Wait for a new valid motor frame with mapped joints. IMU and joy use the
    // latest samples. On timeout, return false and leave feedback unchanged.
    bool wait_feedback(Feedback& feedback, std::chrono::milliseconds timeout) const;
    Diagnostics diagnostics() const;

    // Motion & target execution (Layer 03)
    void start_control(bool require_imu = false);
    // Close the old source, then stop its model and call start_control() for the next one.
    // Blend from the last published target once the first fresh, same-space target arrives.
    void begin_handover(std::chrono::milliseconds duration);
    void stop_control(StopMode mode = StopMode::Idle);
    void reset_joints();
    void move_to(const JointVector& position);
    MotionTask reset_joints_async();
    MotionTask move_to_async(const JointVector& position);
    void update_target(const JointVector& position);
    void update_target(const JointTarget& target);
    void update_motor_target(const MotorTarget& target);

    // Parameter maintenance
    std::uint32_t read_motor_parameter(std::uint32_t motor, std::uint32_t address);
    void write_motor_parameter(std::uint32_t motor, std::uint32_t address, std::uint32_t value);

    // Optional Layer-04 event hooks (dispatched outside SDK internal locks)
    using JoyCallback = std::function<void(const JoyData&, bool initial)>;
    using StatusCallback = std::function<void(const DeviceStatus&)>;
    void on_joy(JoyCallback callback);
    void on_status(StatusCallback callback);

    // Explicitly invoke Layer-01 safety protection (revokes targets and requests disable)
    void trip_safety(const std::string& reason);

    // Wait for SIGINT/SIGTERM or duration (restores prior handlers on return)
    void wait(double seconds = 0);
    void rethrow_if_failed() const;

    template <class T, class... Args>
    std::shared_ptr<T> make_model(Args&&... args) {
        static_assert(std::is_base_of_v<ModelHandle, T>,
                      "model must derive from open_bridge::sdk::Model");
        auto model = std::make_shared<T>(*this, std::forward<Args>(args)...);
        adopt(model);
        return model;
    }

private:
    friend struct internal::RobotBridge;
    struct Impl;
    explicit Robot(std::shared_ptr<Impl> impl);
    void adopt(const std::shared_ptr<ModelHandle>& model);

    std::shared_ptr<Impl> impl_;
};

// Locate bundled models/ directory next to the running binary, or fallback path.
std::string resolve_model_path(const std::string& configured_path,
                               const std::string& fallback_models_dir = "");

}  // namespace open_bridge::sdk

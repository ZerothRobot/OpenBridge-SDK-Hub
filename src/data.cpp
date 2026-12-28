#include "detail/data.hpp"
#include "open_bridge_comms/message_utils.hpp"
#include <algorithm>

namespace open_bridge::sdk::internal {

Data::Data(const MotionConfig& c, const comms::detail::RobotIo& node,
           const JointMapping& mapping, const MotorLayoutClient& layout)
    : mapping_(mapping),
      layout_(layout),
      imu_state_(node.channels.subscriber.ImuStatus([this](const comms::ImuDriverState& value) {
          {
              std::lock_guard<std::mutex> lock(mutex_);
              state_.imu_status = value;
              if (state_.imu.header.boot_id != value.header.boot_id) {
                  if (state_.imu.header.boot_id) state_.imu = {};
                  first_imu_ = {};
                  state_.imu.header.boot_id = value.header.boot_id;
              }
          }
          notify_status_outside_lock();
      })),
      driver_state_(node.channels.subscriber.MotorStatus(
          [this, remote = c.transport == Transport::DdsRemote](const comms::MotorDriverState& value) {
              {
                  std::lock_guard<std::mutex> lock(mutex_);
                  const auto& h = value.header;
                  const auto& previous = state_.motor_status.header;
                  const auto status_ns = local_sample_time(h.stamp_ns, header(0, 0), remote);
                  if (!h.boot_id || h.boot_id == retired_motor_boot_ ||
                      (h.boot_id == previous.boot_id && h.sequence_id <= previous.sequence_id) ||
                      !status_ns ||
                      !valid_status_mode(value.mode) || !valid_fault(value.fault) ||
                      !valid_local_override(value.local_override) ||
                      !comms::apply_status(value, state_.motor)) {
                      return;
                  }
                  if (h.boot_id != previous.boot_id) {
                      retired_motor_boot_ = previous.boot_id;
                      boot_stamp_ns_ = h.stamp_ns;
                      first_motor_ = {};
                      state_.joints = {};
                      state_.ankle_jacobians = {};
                      state_.mapping_valid = false;
                      mapping_error_.clear();
                  }
                  const auto mode = motor_mode(value.mode);
                  if (h.boot_id != previous.boot_id ||
                      state_.motor_status.activation_id != value.activation_id ||
                      !motor_active(mode)) {
                      control_start_ns_ = 0;
                      position_error_.clear();
                      first_position_ = true;
                  }
                  // A target can be published before its status acknowledgement arrives.
                  const bool controlling = mode == MotorMode::Resetting || mode == MotorMode::Holding ||
                                           mode == MotorMode::Controlling;
                  if (!controlling && status_ns >= control_start_ns_) {
                      control_start_ns_ = 0;
                  } else if (controlling && !control_start_ns_) {
                      control_start_ns_ = status_ns;
                      position_windows_ = {};
                  }
                  state_.motor_status = value;
                  state_.power = PowerState(value.power);
                  auto& motor = state_.motor;
                  if (!motor_active(mode) && mode != MotorMode::Disabled &&
                      mode != MotorMode::PreRun) {
                      motor.feedback_valid = 0;
                      state_.mapping_valid = false;
                  }
                  wakeup_.notify();
                  changed_.notify_all();
              }
              notify_status_outside_lock();
          })),
      joy_state_(node.channels.subscriber.JoyStatus([this](const comms::JoyDriverState& value) {
          {
              std::lock_guard<std::mutex> lock(mutex_);
              state_.joy_status = value;
              if (value.state != 1) state_.joy.connected = false;
          }
          notify_status_outside_lock();
      })),
      joy_data_(node.channels.subscriber.Joy([this](const comms::Joy& m) {
          JoyData joy{};
          joy.connected = !m.axes.empty() || !m.buttons.empty();
          joy.axis_count = static_cast<std::uint32_t>(std::min(m.axes.size(), joy.axes.size()));
          joy.button_count =
              static_cast<std::uint32_t>(std::min(m.buttons.size(), joy.buttons.size()));
          std::copy_n(m.axes.begin(), joy.axis_count, joy.axes.begin());
          std::copy_n(m.buttons.begin(), joy.button_count, joy.buttons.begin());
          bool initial = false;
          {
              std::lock_guard<std::mutex> lock(mutex_);
              const auto now = monotonic_ns();
              initial = !state_.joy.connected || !fresh(state_.joy.sample_ns, now, kJoyTimeoutSeconds);
              joy.sample_ns = now;
              state_.joy = joy;
          }
          JoyObserver cb;
          {
              std::lock_guard<std::mutex> lock(observer_mutex_);
              cb = joy_observer_;
          }
          if (cb) cb(joy, initial);
      })) {
    const bool remote = c.transport == Transport::DdsRemote;
    // A remote wall clock can jump forward. Confirm a new offset against the
    // next sample without letting an isolated outlier move the watermark.
    const auto valid_time = [remote, slack = std::int64_t(c.feedback_timeout * 1e9)](
                                const Header& sample, const Header& previous, Header& first) {
        if (!sample.monotonic_ns || sample.stamp_ns <= previous.stamp_ns) return false;
        if (!remote) return true;
        const auto consistent = [&](const Header& base) {
            return base.monotonic_ns && sample.stamp_ns > base.stamp_ns &&
                   sample.monotonic_ns >= base.monotonic_ns &&
                   sample.stamp_ns - base.stamp_ns <= sample.monotonic_ns - base.monotonic_ns + slack;
        };
        if (consistent(previous) || (consistent(first) && sample.monotonic_ns - first.monotonic_ns <= slack)) {
            first = {};
            return true;
        }
        first = sample;
        return false;
    };

    const auto receive_motor = [this, valid_time](std::int64_t stamp, const auto& decode) {
        open_bridge::MotorState sample;
        JointFeedback joints;
        std::uint64_t sequence, activation;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!accept_motor_locked(stamp)) return;
            sample = state_.motor;
            if (!decode(sample) || !valid_time(sample.header, state_.motor.header, first_motor_)) return;
            sequence = state_.motor.feedback_sequence;
            activation = state_.motor_status.activation_id;
            joints = state_.joints;
        }

        AnkleJacobians jacobians{};
        std::string error;
        bool mapped = false;
        try {
            const auto expected = mapping_.joint_count();
            if (sample.motor_count != expected) {
                error = "driver motor_count (" + std::to_string(sample.motor_count) +
                        ") != configured joint count (" + std::to_string(expected) + ")";
            } else {
                mapping_.feedback(sample, joints, jacobians);
                mapped = true;
            }
        } catch (const std::exception& e) {
            error = e.what();
        }

        // Only publish a coherent feedback frame. Status/ownership can change
        // independently during FK, so never overwrite those fields from sample.
        std::lock_guard<std::mutex> lock(mutex_);
        auto& motor = state_.motor;
        if (state_.motor_status.activation_id != activation ||
            motor.header.boot_id != sample.header.boot_id || motor.feedback_sequence != sequence ||
            motor.motor_count != sample.motor_count || !accept_motor_locked(stamp)) return;
        motor.header = sample.header;
        motor.feedback_sequence = sample.feedback_sequence;
        motor.feedback_valid = sample.feedback_valid;
        motor.position = sample.position;
        motor.velocity = sample.velocity;
        motor.effort = sample.effort;
        motor.nominal_effort = sample.nominal_effort;
        motor.sample_ns = sample.sample_ns;
        state_.mapping_valid = mapped;
        state_.joints = mapped ? joints : JointFeedback{};
        state_.ankle_jacobians = jacobians;
        mapping_error_ = std::move(error);
        // Latch the first violation before another decoded frame can replace this one.
        const auto mode = motor_mode(motor.mode);
        if (mapped && motor_active(mode) && position_error_.empty()) {
            position_error_ = validate_feedback_position(joints, mapping_.config(),
                                                          &position_windows_, control_start_ns_);
            first_position_ = false;
            if (!position_error_.empty()) wakeup_.notify();
        }
        changed_.notify_all();
    };

    transport_ = make_transport(
        node, c.transport,
        {[this, valid_time](const open_bridge::ImuState& sample) {
             if (sample.header.version != open_bridge::kVersion) return;
             std::lock_guard<std::mutex> lock(mutex_);
             const auto boot = state_.imu.header.boot_id;
             if ((boot && sample.header.boot_id && sample.header.boot_id != boot) ||
                 !valid_time(sample.header, state_.imu.header, first_imu_)) return;
             state_.imu = sample;
             if (!sample.header.boot_id) state_.imu.header.boot_id = boot;
         },
         [receive_motor](const comms::MotorSamples& value) {
             receive_motor(value.header.stamp_ns, [&](auto& sample) {
                 return comms::apply_samples(value, sample);
             });
         },
         [receive_motor, remote](const comms::JointState& value) {
             receive_motor(comms::stamp_ns(value.header), [&](auto& sample) {
                 return comms::read_feedback(value, sample, remote);
             });
         }});
}

bool Data::accept_motor_locked(std::int64_t stamp) const {
    const auto& s = state_.motor;
    const auto mode = motor_mode(s.mode);
    return layout_.matches(s.header.boot_id) && state_.power != PowerState::Off &&
           mode != MotorMode::PoweringOff && mode != MotorMode::PoweringOn &&
           stamp >= boot_stamp_ns_;
}

void Data::notify_status_outside_lock() {
    StatusObserver cb;
    {
        std::lock_guard<std::mutex> lock(observer_mutex_);
        cb = status_observer_;
    }
    if (cb) cb();
}

Data::~Data() { close(); }

void Data::close() {
    observe_joy({});
    observe_status({});
    if (transport_) transport_->close();
    joy_data_.Close();
    joy_state_.Close();
    driver_state_.Close();
    imu_state_.Close();
    changed_.notify_all();
    wakeup_.notify();
}

void Data::observe_joy(JoyObserver observer) {
    std::lock_guard<std::mutex> lock(observer_mutex_);
    joy_observer_ = std::move(observer);
}

void Data::observe_status(StatusObserver observer) {
    std::lock_guard<std::mutex> lock(observer_mutex_);
    status_observer_ = std::move(observer);
}

Measurements Data::snapshot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    Measurements out;
    copy_locked(out);
    return out;
}

void Data::copy_locked(Measurements& out) const {
    out = state_;
    if (!fresh(out.joy.sample_ns, monotonic_ns(), kJoyTimeoutSeconds)) {
        out.joy.connected = false;
    }
}

}  // namespace open_bridge::sdk::internal

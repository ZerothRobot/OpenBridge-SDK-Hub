#pragma once
#include "open_bridge/sdk.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace open_bridge::sdk {

namespace internal { class ModelRunner; class RunnerModel; }

enum class TargetInterpolation { None, Hermite };

// Optional ONNX inference base class (provided by open_bridge::sdk_onnx).
// Zero ONNX Runtime header exposure in public ABI.
class Model : public ModelHandle {
public:
    struct Statistics {
        std::uint64_t completed{};
        std::int64_t last_started_ns{}, last_completed_ns{}, last_duration_ns{};
    };

    Statistics statistics() const;
    void rethrow_if_failed() const override;
    ~Model() override;
    Model(const Model&) = delete;
    Model& operator=(const Model&) = delete;

    void start(double inference_hz);
    // Optional position interpolation over one model period. Feed-forward
    // velocity, effort, gains and the original command deadline are unchanged.
    void start(double inference_hz, TargetInterpolation interpolation);
    void stop() override;

protected:
    Model(Robot& robot, const std::string& model_path, double trained_hz = 0);
    // Applies to set_input().joints and update_target() for this model only.
    // Motor maps pitch/roll slots to direction-corrected L/R motor axes, respectively.
    // Missing ankle motor gains default to kp=50, kd=1.2.
    Model(Robot& robot, const std::string& model_path, double trained_hz, AnkleSpace ankle_space);

    virtual void set_input(const Feedback& feedback) = 0;
    virtual void set_output() = 0;

    const RobotModel& robot_model() const;

    void bind_input(const std::string& name, std::vector<float>& values,
                    const std::vector<std::int64_t>& shape = {});
    void bind_input(const std::string& name, std::vector<double>& values,
                    const std::vector<std::int64_t>& shape = {});
    void bind_input(const std::string& name, std::vector<std::int32_t>& values,
                    const std::vector<std::int64_t>& shape = {});
    void bind_input(const std::string& name, std::vector<std::int64_t>& values,
                    const std::vector<std::int64_t>& shape = {});

    void bind_output(const std::string& name, std::vector<float>& values,
                     const std::vector<std::int64_t>& shape = {});
    void bind_output(const std::string& name, std::vector<double>& values,
                     const std::vector<std::int64_t>& shape = {});
    void bind_output(const std::string& name, std::vector<std::int32_t>& values,
                     const std::vector<std::int64_t>& shape = {});
    void bind_output(const std::string& name, std::vector<std::int64_t>& values,
                     const std::vector<std::int64_t>& shape = {});

    void update_target(const JointVector& position);
    void update_target(const JointTarget& target);

    // True in the first set_input() after each start(); reset model history here.
    bool first_step() const;

    // Read-only custom metadata and tensor descriptors of the loaded ONNX model.
    struct TensorDesc {
        std::string name;
        std::vector<std::int64_t> shape;
        std::size_t element_count() const;
    };
    const std::map<std::string, std::string>& model_metadata() const;
    const std::vector<TensorDesc>& input_tensors() const;
    const std::vector<TensorDesc>& output_tensors() const;

    // Synchronous single-shot inference (for constructor-time reference preloading;
    // must not be called while start() is running).
    void run_once();

private:
    friend class internal::RunnerModel;
    Model(std::unique_ptr<internal::ModelRunner> runner, Robot& robot, double trained_hz);
    Model(std::unique_ptr<internal::ModelRunner> runner, Robot& robot, double trained_hz,
          AnkleSpace ankle_space);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// Map model-ordered joint names onto active RobotModel slot indices.
// Throws if any required joint is missing from the active configuration or duplicated.
inline std::vector<std::size_t> resolve_model_joints(
    const RobotModel& model, const std::vector<std::string>& model_joint_names) {
    if (model_joint_names.empty()) {
        throw std::invalid_argument("model_joint_names must not be empty");
    }
    std::vector<std::size_t> mapping;
    mapping.reserve(model_joint_names.size());
    std::set<std::size_t> seen;
    for (const auto& name : model_joint_names) {
        const auto index = model.find_joint(name);
        if (!index) {
            throw std::runtime_error("model requires inactive or unknown joint: " + name);
        }
        if (!seen.insert(*index).second) {
            throw std::invalid_argument("duplicate joint in model_joint_names: " + name);
        }
        mapping.push_back(*index);
    }
    return mapping;
}

// Common lightweight observation helpers shared by Walk and product policies.
inline std::array<double, 3> projected_gravity(const std::array<double, 4>& q) {
    double norm = 0.0;
    for (double v : q) {
        if (!std::isfinite(v)) throw std::runtime_error("non-finite IMU quaternion");
        norm += v * v;
    }
    if (norm < 0.5 || norm > 1.5) throw std::runtime_error("invalid IMU quaternion norm");
    const double w = q[0], x = q[1], y = q[2], z = q[3];
    return {2.0 * (w * y - x * z) / norm,
            -2.0 * (w * x + y * z) / norm,
            -(w * w - x * x - y * y + z * z) / norm};
}

template <std::size_t Steps>
class ObservationHistory {
public:
    explicit ObservationHistory(std::size_t width) : width_(width), values_(Steps * width, 0.0f) {}

    void reset() {
        seeded_ = false;
        std::fill(values_.begin(), values_.end(), 0.0f);
    }

    void push(const float* data, std::size_t count) {
        const std::size_t n = count < width_ ? count : width_;
        if (!seeded_) {
            for (std::size_t i = 0; i < Steps; ++i) {
                std::copy_n(data, n, values_.begin() + i * width_);
            }
            seeded_ = true;
            return;
        }
        std::copy(values_.begin() + width_, values_.end(), values_.begin());
        std::copy_n(data, n, values_.end() - width_);
    }

    template <std::size_t N>
    void push(const std::array<float, N>& frame) {
        push(frame.data(), N);
    }

    void push(const std::vector<float>& frame) {
        push(frame.data(), frame.size());
    }

    const std::vector<float>& values() const noexcept { return values_; }

private:
    std::size_t width_;
    std::vector<float> values_;
    bool seeded_{false};
};

}  // namespace open_bridge::sdk

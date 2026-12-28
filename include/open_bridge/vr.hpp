#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace open_bridge::sdk {

class Robot;

struct VrOptions {
    std::vector<std::string> interfaces{"lo"};
    std::string topic_namespace;
};

// Indices also select bits in both validity masks.
enum class VrJoint : std::uint8_t {
    Pelvis, LeftHip, RightHip, Spine1, LeftKnee, RightKnee, Spine2, LeftAnkle,
    RightAnkle, Spine3, LeftFoot, RightFoot, Neck, LeftCollar, RightCollar, Head,
    LeftShoulder, RightShoulder, LeftElbow, RightElbow, LeftWrist, RightWrist,
    LeftHand, RightHand
};

struct VrPose {
    std::int64_t stamp_ns{};  // Gateway Unix time. Right-handed vr_floor, Z up, metres.
    struct Position { double x{}, y{}, z{}; } position;
    struct Orientation { double x{}, y{}, z{}, w{1}; } orientation;
};

struct VrBodyFrame {
    std::int64_t stamp_ns{};
    std::uint64_t session_id{}, sequence_id{};
    std::uint64_t capture_time_ns{};  // Headset monotonic clock
    std::uint64_t receive_mono_ns{};  // Gateway monotonic clock
    bool tracking{};
    std::uint32_t position_valid_mask{}, orientation_valid_mask{};
    std::array<VrPose, 24> joints{};

    const VrPose& joint(VrJoint id) const { return joints.at(static_cast<std::size_t>(id)); }
    bool position_valid(VrJoint id) const {
        const auto bit = static_cast<unsigned>(id);
        return tracking && bit < joints.size() && (position_valid_mask & (1u << bit));
    }
    bool orientation_valid(VrJoint id) const {
        const auto bit = static_cast<unsigned>(id);
        return tracking && bit < joints.size() && (orientation_valid_mask & (1u << bit));
    }
};

struct VrJoy {
    std::int64_t stamp_ns{};
    std::array<float, 4> axes{};  // Stick X/Y, trigger, grip
    std::array<std::int32_t, 4> buttons{};  // Primary, secondary, stick, menu
    std::uint32_t axes_valid_mask{}, buttons_valid_mask{};
};

struct VrStatus {
    std::int64_t stamp_ns{};
    std::uint64_t session_id{};
    std::uint32_t state{};  // 0 disconnected, 1 connected, 99 OTA pre-run
    bool connected{}, body_tracking{}, head_tracking{}, left_tracking{}, right_tracking{};
    std::array<std::uint32_t, 2> axes_valid_mask{}, buttons_valid_mask{};  // Left, right
    bool rtt_valid{};
    float rtt_ms{}, jitter_ms{}, body_hz{};
    std::uint64_t body_received{}, body_sequence_gaps{};
};

class Vr {
public:
    explicit Vr(const VrOptions& options = {});
    explicit Vr(Robot& robot);
    ~Vr();
    Vr(const Vr&) = delete;
    Vr& operator=(const Vr&) = delete;

    std::optional<VrBodyFrame> body() const;
    std::optional<VrStatus> status() const;
    // Device subscriptions start on first use. No fresh sample returns nullopt.
    std::optional<VrPose> head_pose() const;
    std::optional<VrPose> left_pose() const;
    std::optional<VrPose> right_pose() const;
    std::optional<VrJoy> left_joy() const;
    std::optional<VrJoy> right_joy() const;

    using BodyCallback = std::function<void(const VrBodyFrame&)>;
    using StatusCallback = std::function<void(const VrStatus&)>;
    // Keep callbacks short. Pass an empty function to unsubscribe from notifications.
    void on_body(BodyCallback callback);
    void on_status(StatusCallback callback);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace open_bridge::sdk

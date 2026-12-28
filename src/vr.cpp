#include "open_bridge/vr.hpp"
#include "detail/robot_bridge.hpp"
#include "open_bridge_comms/sensor_dds.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <mutex>
#include <stdexcept>

namespace open_bridge::sdk {
namespace {
namespace wire = comms::vr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;
using Body = wire::BodyFrame;
constexpr std::array<wire::Pose Body::*, 24> members{{
    &Body::pelvis, &Body::left_hip, &Body::right_hip, &Body::spine_1,
    &Body::left_knee, &Body::right_knee, &Body::spine_2, &Body::left_ankle,
    &Body::right_ankle, &Body::spine_3, &Body::left_foot, &Body::right_foot,
    &Body::neck, &Body::left_collar, &Body::right_collar, &Body::head,
    &Body::left_shoulder, &Body::right_shoulder, &Body::left_elbow, &Body::right_elbow,
    &Body::left_wrist, &Body::right_wrist, &Body::left_hand, &Body::right_hand
}};

bool valid_header(const vexis::std_msgs::msg::Header& h) {
    return h.stamp.nanosec < 1'000'000'000 && comms::stamp_ns(h) > 0 && h.frame_id == "vr_floor";
}

bool decode(const wire::Pose& src, std::int64_t stamp, bool rotation, VrPose& out) {
    const auto& p = src.position;
    const auto& q = src.orientation;
    const auto norm = q.x*q.x + q.y*q.y + q.z*q.z + q.w*q.w;
    if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
        !std::isfinite(norm) || (rotation && std::abs(norm - 1) > 0.05)) return false;
    out = {stamp, {p.x, p.y, p.z}, {q.x, q.y, q.z, q.w}};
    return true;
}

template<class T>
struct Latest {
    std::optional<T> data;
    Clock::time_point received{};
    bool fresh(Clock::duration age = 300ms) const {
        return data && Clock::now() - received < age;
    }
    void set(const T& value) {
        data = value;
        received = Clock::now();
    }
};

template<class Endpoint>
Endpoint checked(Endpoint endpoint) {
    if (!endpoint.Ok()) throw std::runtime_error(endpoint.LastError());
    return endpoint;
}
}  // namespace

struct Vr::Impl {
    explicit Impl(std::shared_ptr<comms::robot::Node> owner) : node(std::move(owner)) {
        auto& sub = node->channels.subscriber;
        status_sub = checked(sub.VrStatus([this](const wire::VrStatus& m) { receive(m); }));
        body_sub = checked(sub.VrBody([this](const Body& m) { receive(m); }));
    }

    void receive(const wire::VrStatus& m) {
        if (!valid_header(m.header) || (m.state != 0 && m.state != 1 && m.state != 99) ||
            m.connected != (m.state == 1) || (m.connected && !m.session_id) ||
            !std::isfinite(m.body_hz) || m.body_hz < 0 || !std::isfinite(m.rtt_ms) ||
            m.rtt_ms < 0 || !std::isfinite(m.jitter_ms) || m.jitter_ms < 0) return;
        for (unsigned i = 0; i < 2; ++i) {
            if ((m.axes_valid_mask[i] | m.buttons_valid_mask[i]) & ~15u) return;
        }
        VrStatus s{comms::stamp_ns(m.header), m.session_id, m.state, m.connected,
            m.body_tracking, m.head_tracking, m.left_tracking, m.right_tracking,
            m.axes_valid_mask, m.buttons_valid_mask, m.rtt_valid, m.rtt_ms, m.jitter_ms,
            m.body_hz, m.body_received, m.body_sequence_gaps};
        StatusCallback callback;
        {
            std::lock_guard lock(mutex);
            if (!s.connected || !status.fresh(1s) || status.data->session_id != s.session_id) {
                poses = {};
                joys = {};
                if (!s.connected || (body.data && body.data->session_id != s.session_id)) body = {};
            }
            if (!s.head_tracking) poses[0] = {};
            if (!s.left_tracking) poses[1] = {};
            if (!s.right_tracking) poses[2] = {};
            status.set(s);
            callback = status_callback;
        }
        if (callback) callback(s);
    }

    void receive(const Body& m) {
        if (!valid_header(m.header) || !m.session_id || !m.capture_time_ns || !m.receive_mono_ns ||
            (m.position_valid_mask | m.orientation_valid_mask) >> 24 ||
            (!m.tracking && (m.position_valid_mask || m.orientation_valid_mask))) return;
        VrBodyFrame f{comms::stamp_ns(m.header), m.session_id, m.sequence_id, m.capture_time_ns,
                      m.receive_mono_ns, m.tracking, m.position_valid_mask, m.orientation_valid_mask};
        for (std::size_t i = 0; i < members.size(); ++i) {
            if (!decode(m.*members[i], f.stamp_ns, f.orientation_valid_mask & (1u << i),
                        f.joints[i])) return;
        }
        BodyCallback callback;
        {
            std::lock_guard lock(mutex);
            if (body.data && f.session_id == body.data->session_id &&
                (f.sequence_id <= body.data->sequence_id ||
                 f.capture_time_ns <= body.data->capture_time_ns)) return;
            if (status.fresh(1s) && status.data->connected && status.data->session_id != f.session_id)
                return;
            body.set(f);
            callback = body_callback;
        }
        if (callback) callback(f);
    }

    bool connected() {
        return status.fresh(1s) && status.data->connected && status_sub.GetMatchedCount() > 0;
    }

    std::optional<VrPose> pose(unsigned i) {
        std::call_once(pose_once[i], [&] {
            auto fn = [this, i](const wire::PoseStamped& m) {
                VrPose p;
                if (!valid_header(m.header) || !decode(m.pose, comms::stamp_ns(m.header), true, p)) return;
                std::lock_guard lock(mutex);
                if (status.fresh(1s) && status.data->connected) poses[i].set(p);
            };
            auto& sub = node->channels.subscriber;
            pose_sub[i] = checked(i == 0 ? sub.VrHeadPose(fn) :
                                  i == 1 ? sub.VrLeftPose(fn) : sub.VrRightPose(fn));
        });
        std::lock_guard lock(mutex);
        if (!connected() || !poses[i].fresh() || pose_sub[i].GetMatchedCount() <= 0) return {};
        const auto& s = *status.data;
        if (!(i == 0 ? s.head_tracking : i == 1 ? s.left_tracking : s.right_tracking)) return {};
        return poses[i].data;
    }

    std::optional<VrJoy> joy(unsigned i) {
        std::call_once(joy_once[i], [&] {
            auto fn = [this, i](const comms::Joy& m) {
                if (!valid_header(m.header) || m.axes.size() != 4 || m.buttons.size() != 4) return;
                VrJoy j;
                j.stamp_ns = comms::stamp_ns(m.header);
                for (unsigned k = 0; k < 4; ++k) {
                    if (!std::isfinite(m.axes[k]) || m.axes[k] > 1 || m.axes[k] < (k < 2 ? -1 : 0) ||
                        (m.buttons[k] != 0 && m.buttons[k] != 1)) return;
                    j.axes[k] = m.axes[k];
                    j.buttons[k] = m.buttons[k];
                }
                std::lock_guard lock(mutex);
                if (!status.fresh(1s) || !status.data->connected) return;
                j.axes_valid_mask = status.data->axes_valid_mask[i];
                j.buttons_valid_mask = status.data->buttons_valid_mask[i];
                joys[i].set(j);
            };
            auto& sub = node->channels.subscriber;
            joy_sub[i] = checked(i == 0 ? sub.VrLeftJoy(fn) : sub.VrRightJoy(fn));
        });
        std::lock_guard lock(mutex);
        if (!connected() || !joys[i].fresh() || joy_sub[i].GetMatchedCount() <= 0) return {};
        auto j = *joys[i].data;
        j.axes_valid_mask &= status.data->axes_valid_mask[i];
        j.buttons_valid_mask &= status.data->buttons_valid_mask[i];
        return j;
    }

    std::shared_ptr<comms::robot::Node> node;
    std::mutex mutex;
    BodyCallback body_callback;
    StatusCallback status_callback;
    Latest<VrBodyFrame> body;
    Latest<VrStatus> status;
    std::array<Latest<VrPose>, 3> poses;
    std::array<Latest<VrJoy>, 2> joys;
    std::array<std::once_flag, 3> pose_once;
    std::array<std::once_flag, 2> joy_once;
    // Destruct endpoints before any state their callbacks access.
    comms::ChannelSubscriber<wire::StatusChannel> status_sub;
    comms::ChannelSubscriber<wire::BodyChannel> body_sub;
    std::array<comms::ChannelSubscriber<wire::PoseChannel>, 3> pose_sub;
    std::array<comms::ChannelSubscriber<comms::DDSChannelJoyData>, 2> joy_sub;
};

Vr::Vr(const VrOptions& options) {
    auto node = checked(comms::robot::InitClient({options.topic_namespace, true, options.interfaces}));
    impl_ = std::make_unique<Impl>(std::make_shared<comms::robot::Node>(std::move(node)));
}
Vr::Vr(Robot& robot) : impl_(std::make_unique<Impl>(internal::RobotBridge::impl(robot)->node)) {}
Vr::~Vr() = default;

std::optional<VrBodyFrame> Vr::body() const {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->body.fresh() || impl_->body_sub.GetMatchedCount() <= 0) return {};
    return impl_->body.data;
}

std::optional<VrStatus> Vr::status() const {
    std::lock_guard lock(impl_->mutex);
    if (!impl_->status.fresh(1s) || impl_->status_sub.GetMatchedCount() <= 0) return {};
    return impl_->status.data;
}

std::optional<VrPose> Vr::head_pose() const { return impl_->pose(0); }
std::optional<VrPose> Vr::left_pose() const { return impl_->pose(1); }
std::optional<VrPose> Vr::right_pose() const { return impl_->pose(2); }
std::optional<VrJoy> Vr::left_joy() const { return impl_->joy(0); }
std::optional<VrJoy> Vr::right_joy() const { return impl_->joy(1); }

void Vr::on_body(BodyCallback callback) {
    std::lock_guard lock(impl_->mutex);
    impl_->body_callback.swap(callback);
}
void Vr::on_status(StatusCallback callback) {
    std::lock_guard lock(impl_->mutex);
    impl_->status_callback.swap(callback);
}
}  // namespace open_bridge::sdk

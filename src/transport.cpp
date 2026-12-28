#include "detail/transport.hpp"
#include "open_bridge_comms/message_utils.hpp"

namespace open_bridge::sdk::internal {
namespace {

class ShmTransport final : public MotionTransport {
public:
    ShmTransport(const comms::detail::RobotIo& n, SensorHandlers h)
        : command_(n.channels.publisher.MotorCommand()),
          imu_(n.channels.subscriber.ImuSamples([fn = std::move(h.imu)](open_bridge::ImuState m) {
              m.header.monotonic_ns = local_sample_time(m.header.stamp_ns, header(0, 0));
              fn(m);
          })),
          motor_(n.channels.subscriber.MotorSamples(std::move(h.shm_motor))) {}

    ~ShmTransport() override { close(); }

    bool write(const open_bridge::MotorControl& c, std::uint64_t) override {
        return command_.Write(command_to_system_time(c));
    }

    void close() override {
        imu_.Close();
        motor_.Close();
    }

private:
    comms::ChannelPublisher<comms::SHMChannelMotorControl> command_;
    comms::ChannelSubscriber<comms::SHMChannelImu> imu_;
    comms::ChannelSubscriber<comms::SHMChannelMotorSamples> motor_;
};

class DdsTransport final : public MotionTransport {
public:
    DdsTransport(const comms::detail::RobotIo& n, SensorHandlers h, bool remote)
        : remote_(remote),
          command_(n.channels.publisher.MotorCommandDDS()),
          imu_(n.channels.subscriber.Imu([fn = std::move(h.imu), remote](const comms::Imu& m) {
              fn(comms::from_dds(m, remote));
          })),
          motor_(n.channels.subscriber.MotorFeedback(std::move(h.dds_motor))) {}

    ~DdsTransport() override { close(); }

    bool write(const open_bridge::MotorControl& c, std::uint64_t activation_id) override {
        return command_.Write(comms::to_dds(c, activation_id, remote_));
    }

    void close() override {
        imu_.Close();
        motor_.Close();
    }

private:
    bool remote_;
    comms::ChannelPublisher<comms::DDSChannelMotorCommand> command_;
    comms::ChannelSubscriber<DDSChannelIMU> imu_;
    comms::ChannelSubscriber<DDSChannelJointState> motor_;
};

}  // namespace

std::unique_ptr<MotionTransport> make_transport(
    const comms::detail::RobotIo& node, Transport mode, SensorHandlers handlers) {
    if (mode == Transport::Shm) {
        return std::make_unique<ShmTransport>(node, std::move(handlers));
    }
    return std::make_unique<DdsTransport>(node, std::move(handlers), mode == Transport::DdsRemote);
}

}  // namespace open_bridge::sdk::internal

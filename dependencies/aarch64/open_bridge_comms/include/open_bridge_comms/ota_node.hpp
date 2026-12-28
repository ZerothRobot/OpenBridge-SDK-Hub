#pragma once
#include "open_bridge_comms/actions.hpp"
#include "open_bridge_comms/node_base.hpp"
#include "open_bridge_comms/ota_dds.hpp"

namespace open_bridge::comms::detail {

class FirmwareServiceClients final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceClient<DDSServiceGetMcuInfo> GetMcuInfo() const;
    ServiceClient<DDSServiceGetImuInfo> GetImuInfo() const;
    ServiceClient<DDSServiceGetMotorVersions> GetMotorVersions() const;
    ServiceClient<DDSServiceRebootMcuPower> RebootMcuPower() const;
};
struct FirmwareClientServices {
    explicit FirmwareClientServices(internal::RuntimePtr runtime) : client(std::move(runtime)) {}
    FirmwareServiceClients client;
};

class FirmwareActionClients final : public ActionEndpoints {
public:
    using ActionEndpoints::ActionEndpoints;
    ActionClient<DDSActionUpdateMcuFirmware> UpdateMcuFirmware(
        const DDSActionUpdateMcuFirmware::ResultCallback& result,
        const DDSActionUpdateMcuFirmware::FeedbackCallback& feedback = {}) const;
    ActionClient<DDSActionUpdateMotorFirmware> UpdateMotorFirmware(
        const DDSActionUpdateMotorFirmware::ResultCallback& result,
        const DDSActionUpdateMotorFirmware::FeedbackCallback& feedback = {}) const;
    ActionClient<DDSActionUpdateImuFirmware> UpdateImuFirmware(
        const DDSActionUpdateImuFirmware::ResultCallback& result,
        const DDSActionUpdateImuFirmware::FeedbackCallback& feedback = {}) const;
};
struct FirmwareClientActions {
    explicit FirmwareClientActions(internal::RuntimePtr runtime) : client(std::move(runtime)) {}
    FirmwareActionClients client;
};

}  // namespace open_bridge::comms::detail

namespace open_bridge::comms::ota {
using Options = NodeOptions;

class PublisherChannels final : public TopicChannels {
public:
    using TopicChannels::TopicChannels;
    ChannelPublisher<DDSChannelOtaVersions> OtaVersions() const;
    ChannelPublisher<DDSChannelOtaSystemState> OtaState() const;
};

class ServiceServers final : public ServiceEndpoints {
public:
    using ServiceEndpoints::ServiceEndpoints;
    ServiceServer<DDSServiceStdTrigger> RefreshVersions(
        DDSServiceStdTrigger::Callback callback, Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceInspectOtaBundle> InspectBundle(
        DDSServiceInspectOtaBundle::Callback callback, Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceStartOta> StartOta(
        DDSServiceStartOta::Callback callback, Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceCancelOta> CancelOta(
        DDSServiceCancelOta::Callback callback, Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
    ServiceServer<DDSServiceRevertMcu> RevertMcu(
        DDSServiceRevertMcu::Callback callback, Vexis::TaskQoS qos = Vexis::TaskQoS::kNormal) const;
};

struct Channels {
    explicit Channels(internal::RuntimePtr runtime) : publisher(std::move(runtime)) {}
    PublisherChannels publisher;
};

struct Services {
    explicit Services(internal::RuntimePtr runtime) : client(runtime), server(std::move(runtime)) {}
    detail::FirmwareServiceClients client;
    ServiceServers server;
};

class Node final : public NodeBase<Channels, Services, detail::FirmwareClientActions> {
    using Base = NodeBase<Channels, Services, detail::FirmwareClientActions>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::ota

namespace open_bridge::comms::firmware_ota {
using Options = NodeOptions;

// Local hardware acceptance tool. It has no system OTA or business control endpoints.
class Node final
    : public NodeBase<Vexis::Comms::NoChannels, detail::FirmwareClientServices,
                      detail::FirmwareClientActions> {
    using Base = NodeBase<Vexis::Comms::NoChannels, detail::FirmwareClientServices,
                          detail::FirmwareClientActions>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::firmware_ota

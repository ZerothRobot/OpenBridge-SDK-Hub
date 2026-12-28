#pragma once
#include "open_bridge_comms/detail/audio_client_endpoints.hpp"
#include "open_bridge_comms/node_base.hpp"

namespace open_bridge::comms::audio_client {
using Options = NodeOptions;

struct Channels {
    explicit Channels(internal::RuntimePtr runtime)
        : publisher(runtime), subscriber(std::move(runtime)) {}
    detail::AudioClientPublishers publisher;
    detail::AudioClientSubscribers subscriber;
};

struct Services {
    explicit Services(internal::RuntimePtr runtime) : client(std::move(runtime)) {}
    detail::AudioClientServices client;
};

class Node final : public NodeBase<Channels, Services> {
    using Base = NodeBase<Channels, Services>;

public:
    Node(Node&&) noexcept = default;
    Node& operator=(Node&&) noexcept = default;

private:
    explicit Node(const Options&);
    friend Node Init(const Options&);
};

Node Init(const Options& options = {});
}  // namespace open_bridge::comms::audio_client

#pragma once
#include <string>
#include <vector>
namespace open_bridge::comms {
// Endpoint composition only; each application chooses which endpoints to create.
struct NodeOptions {
    std::string topic_namespace;
    bool enable_pool{true};
    std::vector<std::string> interfaces{"lo"};
    bool internal_shm{true};
};
}

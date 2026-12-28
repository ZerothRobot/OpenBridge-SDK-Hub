#pragma once
#include "open_bridge_comms/comms_config.hpp"
#include "open_bridge_comms/node_config.hpp"
#include "vexis/comms/backends.h"

namespace open_bridge::comms::internal {
using Vexis::Comms::Runtime;
using Vexis::Comms::RuntimeOptions;
using Vexis::Comms::internal::RuntimePtr;

RuntimeOptions NodeRuntimeOptions(const NodeOptions& options, bool include_local_dds = false);
}  // namespace open_bridge::comms::internal

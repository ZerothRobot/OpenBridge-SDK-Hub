#ifndef VEXIS_VEXIS_H_
#define VEXIS_VEXIS_H_

// Vexis C++ SDK unified public header.
// Applications may include this umbrella header or specific layered headers
// under vexis/{base,comms,transport,tf,utils,bag,database,tools}/.

// Layer 0 & 1: Core runtime & transport-neutral registry.
#include "vexis/base/clock.h"
#include "vexis/base/common.h"
#include "vexis/base/pthread_pool.h"
#include "vexis/base/thread_runtime.h"
#include "vexis/base/rate.h"
#include "vexis/base/timeout.h"
#include "vexis/base/type_struct.h"
#include "vexis/base/value_validation.h"
#include "vexis/bag/bag_types.h"
#include "vexis/builtin/register_builtin_channels.h"
#include "vexis/registry/channel_plugin.h"
#include "vexis/registry/channel_registry_runtime.h"
#include "vexis/registry/bag_fields.h"

// Layer 2: Communication transports & codecs.
#if defined(VEXIS_COMPONENT_DDS)
#include "vexis/transport/dds/dds_manager.h"
#include "vexis/transport/dds/dds_action.h"
#include "vexis/transport/dds/dds_channel.h"
#include "vexis/transport/dds/dds_service.h"
#include "vexis/builtin/dds_builtin_channels.h"
#endif

#if defined(VEXIS_COMPONENT_ZENOH)
#include "vexis/transport/zenoh/zenoh_manager.h"
#include "vexis/transport/zenoh/zenoh_channel.h"
#include "vexis/transport/zenoh/zenoh_service.h"
#include "vexis/codec/zenoh_codec.hpp"
#include "vexis/builtin/zenoh_builtin_channels.h"
#endif

#if defined(VEXIS_COMPONENT_SHM)
#include "vexis/transport/shm/shm_manager.h"
#include "vexis/transport/shm/shm_channel.h"
#include "vexis/builtin/shm_builtin_channels.h"
#endif

#if defined(VEXIS_COMPONENT_LCM)
#include "vexis/transport/lcm/lcm_manager.h"
#include "vexis/transport/lcm/lcm_channel.h"
#include "vexis/builtin/lcm_builtin_channels.h"
#endif

#if defined(VEXIS_COMPONENT_MESSAGES) || defined(VEXIS_COMPONENT_DDS) || \
    defined(VEXIS_COMPONENT_ZENOH)
#include "vexis/codec/serialization.hpp"
#endif

#if defined(VEXIS_COMPONENT_DDS) || defined(VEXIS_COMPONENT_ZENOH) || \
    defined(VEXIS_COMPONENT_SHM) || defined(VEXIS_COMPONENT_LCM) || \
    defined(VEXIS_COMPONENT_MCAP)
#include "vexis/registry/channel_registry.h"
#endif

// Comms factories and NodeBase use the selected transports above.
#if defined(VEXIS_COMPONENT_COMMS)
#include "vexis/comms/factories.h"
#include "vexis/comms/node.h"
#endif

// Layer 3: Lightweight TF, Logging & application utilities.
#if defined(VEXIS_COMPONENT_TF)
#include "vexis/tf/tf_math.h"
#if defined(VEXIS_COMPONENT_MESSAGES) || defined(VEXIS_COMPONENT_DDS) || \
    defined(VEXIS_COMPONENT_ZENOH)
#include "vexis/tf/tf_resolver.h"
#include "vexis/tf/tfctl.h"
#endif
#endif

#if defined(VEXIS_COMPONENT_LOG)
#include "vexis/log/logctl.hpp"
#endif

#if defined(VEXIS_COMPONENT_UTILS)
#include "vexis/utils/channel_match.h"
#include "vexis/utils/state_machine.h"
#include "vexis/utils/timer_event.h"
#endif

// Layer 4: Bag/MCAP, Database & System Orchestration Tools.
#if defined(VEXIS_COMPONENT_MCAP)
#include "vexis/bag/mcap_io.h"
#include "vexis/bag/bagctl.h"
#include "vexis/bag/msgctl.h"
#endif

#if defined(VEXIS_COMPONENT_DATABASE)
#include "vexis/database/db_manager.h"
#include "vexis/database/channel_monitor.h"
#include "vexis/database/configctl.h"
#include "vexis/database/datactl.h"
#include "vexis/database/database.h"
#include "vexis/database/paramctl.h"
#endif

#if defined(VEXIS_COMPONENT_TOOLS)
#include "vexis/tools/abnormalctl.h"
#include "vexis/tools/launchctl.h"
#include "vexis/tools/node_manager.h"
#include "vexis/tools/node_types.h"
#include "vexis/tools/nodectl.h"
#endif

#endif  // VEXIS_VEXIS_H_

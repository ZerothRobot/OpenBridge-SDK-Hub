#pragma once
#include "vexis/base/channel_base.h"
#if defined(VEXIS_COMPONENT_DDS)
#include "vexis/transport/dds/dds_channel.h"
#include "vexis/transport/dds/dds_service.h"
#include "vexis/transport/dds/dds_action.h"
#include "vexis/builtin/dds_builtin_channels.h"
#endif
#if defined(VEXIS_COMPONENT_SHM)
#include "vexis/transport/shm/shm_channel.h"
#include "vexis/builtin/shm_builtin_channels.h"
#endif
#if defined(VEXIS_COMPONENT_ZENOH)
#include "vexis/transport/zenoh/zenoh_channel.h"
#include "vexis/transport/zenoh/zenoh_service.h"
#include "vexis/builtin/zenoh_builtin_channels.h"
#endif
#if defined(VEXIS_COMPONENT_LCM)
#include "vexis/transport/lcm/lcm_channel.h"
#include "vexis/builtin/lcm_builtin_channels.h"
#endif

namespace Vexis::Comms::internal {
template<class T> struct Transport;
#if defined(VEXIS_COMPONENT_DDS)
template<class T> struct Transport<DDSChannel<T>> { static constexpr auto value = Common::ChannelTransport::kDDS; };
template<class A, class B> struct Transport<DDSService<A, B>> { static constexpr auto value = Common::ChannelTransport::kDDS; };
template<class... T> struct Transport<DDSAction<T...>> { static constexpr auto value = Common::ChannelTransport::kDDS; };
#endif
#if defined(VEXIS_COMPONENT_SHM)
template<class T> struct Transport<SHMChannel<T>> { static constexpr auto value = Common::ChannelTransport::kShm; };
#endif
#if defined(VEXIS_COMPONENT_ZENOH)
template<class T, class C> struct Transport<ZenohChannel<T, C>> { static constexpr auto value = Common::ChannelTransport::kZenoh; };
template<class A, class B, class C, class D> struct Transport<ZenohService<A, B, C, D>> { static constexpr auto value = Common::ChannelTransport::kZenoh; };
#endif
#if defined(VEXIS_COMPONENT_LCM)
template<class T, class C> struct Transport<LCMChannel<T, C>> { static constexpr auto value = Common::ChannelTransport::kLCM; };
#endif
}  // namespace Vexis::Comms::internal

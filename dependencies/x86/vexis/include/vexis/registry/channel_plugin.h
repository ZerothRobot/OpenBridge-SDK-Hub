#pragma once

// A type library exports this entry point and registers its Channels through
// RegisterChannelTimestampExtractor. It must not initialize nodes/transports.
// The library and host must use compatible Vexis/C++ ABIs and architectures.
namespace Vexis::ChannelRegistry {
inline constexpr const char* kChannelPluginEntry = "vexis_register_channels_v1";
using ChannelPluginRegister = bool (*)();
}

#if defined(__GNUC__)
#define VEXIS_CHANNEL_PLUGIN_EXPORT __attribute__((visibility("default")))
#else
#define VEXIS_CHANNEL_PLUGIN_EXPORT
#endif

extern "C" VEXIS_CHANNEL_PLUGIN_EXPORT bool vexis_register_channels_v1();

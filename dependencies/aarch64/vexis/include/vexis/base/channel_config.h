#ifndef VEXIS_BASE_CHANNEL_CONFIG_H_
#define VEXIS_BASE_CHANNEL_CONFIG_H_

#include <stdint.h>
#include <string>

namespace ChannelManager::Common {
inline constexpr int kMinPthreadNum = 5;
inline constexpr int kMaxPthreadNum = 15;
inline const std::string kLanInterface = "eth2eth";
inline const std::string kInternetInterface = "eth2net";
inline const std::string kInternetServerIp = "0.0.0.0";
inline constexpr uint16_t kInternetServerPort = 10250;

enum Zone {
  kLocalComms = 1,
  kLanComms = (1 << 1),
  kInternetServerComms = (1 << 2),
  kInternetClientComms = (1 << 3),
  kTransportComms = (1 << 4),
  kNodeComms = (1 << 5),
  kZeroCopyComms = (1 << 7)
};

enum TransportConfig {
  kSharedMemoryConfig = 1,
  kUDPConfig = (1 << 1),
  kTCPServerConfig = (1 << 2),
  kTCPClientConfig = (1 << 3)
};
}  // namespace ChannelManager::Common

#endif  // VEXIS_BASE_CHANNEL_CONFIG_H_

#ifndef VEXIS_BASE_DATABASE_CONFIG_H_
#define VEXIS_BASE_DATABASE_CONFIG_H_

#include <stdint.h>
#include <string>

namespace Database::Common {
enum RedisDB {
  kConfDB = 0,
  kParamDB = 1,
  kInfoDB = 2,
  kDataDB = 3
};
inline const std::string kDbHost = "0.0.0.0";
inline constexpr uint16_t kDbPort = 6379;
}  // namespace Database::Common

#endif  // VEXIS_BASE_DATABASE_CONFIG_H_

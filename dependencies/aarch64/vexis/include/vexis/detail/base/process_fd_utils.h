#ifndef VEXIS_DETAIL_BASE_PROCESS_FD_UTILS_H_
#define VEXIS_DETAIL_BASE_PROCESS_FD_UTILS_H_

#include <sys/syscall.h>
#include <unistd.h>

namespace Vexis {
namespace detail {

inline void CloseInheritedFileDescriptors(int keep = -1) {
#if defined(SYS_close_range)
  // Keep descriptors 0, 1, and 2. One syscall avoids an OPEN_MAX-sized loop
  // in every forked child.
  const unsigned next = keep >= 3 ? static_cast<unsigned>(keep) + 1 : 3U;
  if ((keep <= 3 || syscall(SYS_close_range, 3U, keep - 1, 0U) == 0) &&
      syscall(SYS_close_range, next, ~0U, 0U) == 0) {
    return;
  }
#endif

  // Compatibility path for kernels without close_range.
  const long open_max = sysconf(_SC_OPEN_MAX);
  const long limit = open_max > 3 ? open_max : 1024;
  for (long fd = 3; fd < limit; ++fd) {
    if (fd != keep) close(static_cast<int>(fd));
  }
}

}  // namespace detail
}  // namespace Vexis

#endif  // VEXIS_DETAIL_BASE_PROCESS_FD_UTILS_H_

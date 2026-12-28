#ifndef VEXIS_FRAME_MATCH_TYPES_H_
#define VEXIS_FRAME_MATCH_TYPES_H_

// Shared by live ChannelMatch and offline MCAP matching. Kept independent of
// either implementation so libvexis_mcap does not require libvexis_utils.
enum class MatchPolicy {
  kApproximate,
  kExact,
  kCenter,
  kLeftOpen,
  kRightOpen
};

#endif  // VEXIS_FRAME_MATCH_TYPES_H_

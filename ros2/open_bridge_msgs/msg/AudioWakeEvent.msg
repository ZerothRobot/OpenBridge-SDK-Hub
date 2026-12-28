# Robot Unix time when the wake was detected.
std_msgs/Header header
# Empty when unavailable.
string keyword
# 0 through 359, or -1 when unavailable.
int32 angle_deg
# Raw score from -127 through 0, or INT32_MIN when unavailable.
int32 score

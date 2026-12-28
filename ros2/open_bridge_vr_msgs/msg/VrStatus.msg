std_msgs/Header header          # Robot Unix publication time
uint64 session_id
uint32 state                    # 99 during OTA pre-run
bool connected
bool body_tracking
bool head_tracking
bool left_tracking
bool right_tracking
uint32[2] axes_valid_mask       # Left, right
uint32[2] buttons_valid_mask    # Left, right
bool rtt_valid
float32 rtt_ms
float32 jitter_ms
float32 body_hz
uint64 body_received
uint64 body_sequence_gaps

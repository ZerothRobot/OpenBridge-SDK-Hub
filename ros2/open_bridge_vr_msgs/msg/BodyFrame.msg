std_msgs/Header header          # Robot Unix receive time, frame_id = vr_floor
uint64 session_id
uint64 sequence_id
uint64 capture_time_ns          # Headset monotonic clock
uint64 receive_mono_ns          # Robot monotonic clock, for local freshness checks
bool tracking
uint32 position_valid_mask
uint32 orientation_valid_mask

# Joint numbers are bit indices in both validity masks.
geometry_msgs/Pose pelvis           #  0
geometry_msgs/Pose left_hip         #  1
geometry_msgs/Pose right_hip        #  2
geometry_msgs/Pose spine_1          #  3
geometry_msgs/Pose left_knee        #  4
geometry_msgs/Pose right_knee       #  5
geometry_msgs/Pose spine_2          #  6
geometry_msgs/Pose left_ankle       #  7
geometry_msgs/Pose right_ankle      #  8
geometry_msgs/Pose spine_3          #  9
geometry_msgs/Pose left_foot        # 10
geometry_msgs/Pose right_foot       # 11
geometry_msgs/Pose neck             # 12
geometry_msgs/Pose left_collar      # 13
geometry_msgs/Pose right_collar     # 14
geometry_msgs/Pose head             # 15
geometry_msgs/Pose left_shoulder    # 16
geometry_msgs/Pose right_shoulder   # 17
geometry_msgs/Pose left_elbow       # 18
geometry_msgs/Pose right_elbow      # 19
geometry_msgs/Pose left_wrist       # 20
geometry_msgs/Pose right_wrist      # 21
geometry_msgs/Pose left_hand        # 22
geometry_msgs/Pose right_hand       # 23

open_bridge_msgs/DataHeader header
uint64 target_boot_id
uint64 activation_id
uint64 session
uint64 target_sequence
int64 valid_until_ns # Unix system deadline; subtract header.stamp_ns to obtain lifetime
uint32 clock_policy # 0=synchronized system publication, 1=arrival + lifetime
uint32 has_target
uint32 motor_count
uint32 mode
float64[24] position
float64[24] velocity
float64[24] effort
float64[24] kp
float64[24] kd

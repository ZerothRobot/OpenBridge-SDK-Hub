#pragma once
#include <cstddef>

namespace open_bridge::comms {

// Internal SHM topics (same-host standard mode)
inline constexpr const char* kImuSamplesTopic = "open_bridge/internal/imu/data";
inline constexpr const char* kMotorSamplesTopic = "open_bridge/internal/motor/feedback";
inline constexpr const char* kMotorControlTopic = "open_bridge/internal/motor/control";

// Public LAN DDS sensor / observation / command topics
inline constexpr const char* kImuTopic = "open_bridge/imu/data";
inline constexpr const char* kImuStatusTopic = "open_bridge/imu/status";
inline constexpr const char* kBatteryStateTopic = "open_bridge/battery/state";
inline constexpr const char* kMotorFeedbackTopic = "open_bridge/motor/feedback";
inline constexpr const char* kMotorStatusTopic = "open_bridge/motor/status";
inline constexpr const char* kMotorCommandTopic = "open_bridge/motor/command";
inline constexpr const char* kMotorTargetTopic = "open_bridge/motor/target";
inline constexpr const char* kJointFeedbackTopic = "open_bridge/joint/feedback";
inline constexpr const char* kJointTargetTopic = "open_bridge/joint/target";
inline constexpr const char* kJoyTopic = "open_bridge/joy";
inline constexpr const char* kJoyStatusTopic = "open_bridge/joy/status";

// VR observations (LAN DDS)
inline constexpr const char* kVrBodyTopic = "open_bridge/vr/body";
inline constexpr const char* kVrHeadPoseTopic = "open_bridge/vr/head/pose";
inline constexpr const char* kVrLeftPoseTopic = "open_bridge/vr/left/pose";
inline constexpr const char* kVrRightPoseTopic = "open_bridge/vr/right/pose";
inline constexpr const char* kVrLeftJoyTopic = "open_bridge/vr/left/joy";
inline constexpr const char* kVrRightJoyTopic = "open_bridge/vr/right/joy";
inline constexpr const char* kVrStatusTopic = "open_bridge/vr/status";

// Isolated Zenoh channels. Only topics receive the rt/ prefix.
inline constexpr const char* kVrBodySampleTopic = "open_bridge/vr/body";
inline constexpr const char* kVrDeviceSampleTopic = "open_bridge/vr/devices";
inline constexpr const char* kVrControlService = "open_bridge/vr/control";
inline constexpr const char* kVrControlStatusTopic = "open_bridge/vr/control/status";
inline constexpr const char* kVrRobotFeedbackTopic = "open_bridge/vr/robot/feedback";
inline constexpr const char* kVrPingTopic = "open_bridge/vr/ping";
inline constexpr const char* kVrPongTopic = "open_bridge/vr/pong";

// Audio topics and services use LAN DDS.
inline constexpr const char* kMicPcmTopic = "open_bridge/audio/mic/pcm";
inline constexpr const char* kMicRawPcmTopic = "open_bridge/audio/mic/raw_pcm";
inline constexpr const char* kMicRawInfoTopic = "open_bridge/audio/mic/raw_info";
inline constexpr const char* kMicTextTopic = "open_bridge/audio/mic/text";
inline constexpr const char* kMicWakeTopic = "open_bridge/audio/mic/wake";
inline constexpr const char* kMicVadTopic = "open_bridge/audio/mic/vad";
inline constexpr const char* kMicStatusTopic = "open_bridge/audio/mic/status";
inline constexpr const char* kSpeakerPcmTopic = "open_bridge/audio/speaker/pcm";
inline constexpr const char* kSpeakerStateTopic = "open_bridge/audio/speaker/state";
inline constexpr const char* kSpeakerStatusTopic = "open_bridge/audio/speaker/status";
inline constexpr const char* kSpeakerVolumeTopic = "open_bridge/audio/speaker/volume";
inline constexpr const char* kPlayAudioService = "open_bridge/audio/speaker/play";
inline constexpr const char* kSpeakService = "open_bridge/audio/speaker/speak";
inline constexpr const char* kControlPlaybackService = "open_bridge/audio/speaker/control";
inline constexpr const char* kSetSpeakerVolumeService = "open_bridge/audio/speaker/set_volume";

// Application-level business topics
inline constexpr const char* kRobotCommandTopic = "robot_command";
inline constexpr const char* kRobotStateTopic = "robot_state";
inline constexpr const char* kVrTeleopStateTopic = "vr_teleop_state";
inline constexpr const char* kVrTeleopExitReasonTopic = "vr_teleop_exit_reason";
inline constexpr const char* kStrategyStatusTopic = "strategy_status";
inline constexpr const char* kCmdVelTopic = "cmd_vel";
inline constexpr const char* kVelocitySourceTopic = "velocity_source";

// Local-only safety topics and services (joy_driver <-> mcu_driver)
inline constexpr const char* kLocalMotorStatusTopic = "open_bridge/internal/motor/status";
inline constexpr const char* kLocalJoyDisableService = "open_bridge/internal/joy/disable";
inline constexpr const char* kLocalJoyPowerService = "open_bridge/internal/joy/power";

// Public LAN DDS services
inline constexpr const char* kEnableMotorsService = "enable_motors";
inline constexpr const char* kDisableMotorsService = "disable_motors";
inline constexpr const char* kMotorPowerService = "motor_power";
inline constexpr const char* kMaintenanceService = "motor_driver/motor_maintenance";
inline constexpr const char* kGetMotorLayoutService = "motor_driver/get_motor_layout";
inline constexpr const char* kStartControlService = "start_control";
inline constexpr const char* kStopControlService = "stop_control";
inline constexpr const char* kResetJointsService = "reset_joints";
inline constexpr const char* kJogJointService = "jog_joint";

inline constexpr const char* kOtaVersionsTopic = "open_bridge/ota/versions";
inline constexpr const char* kOtaStateTopic = "open_bridge/ota/state";
inline constexpr const char* kGetMcuInfoService = "open_bridge/motor/ota/get_mcu_info";
inline constexpr const char* kGetImuInfoService = "open_bridge/imu/ota/get_imu_info";
inline constexpr const char* kGetMotorVersionsService = "open_bridge/motor/get_motor_versions";
inline constexpr const char* kRebootMcuPowerService = "open_bridge/motor/ota/reboot_mcu";
inline constexpr const char* kRefreshVersionsService = "open_bridge/ota/refresh_versions";
inline constexpr const char* kInspectOtaBundleService = "open_bridge/ota/inspect";
inline constexpr const char* kStartOtaService = "open_bridge/ota/start";
inline constexpr const char* kCancelOtaService = "open_bridge/ota/cancel";
inline constexpr const char* kRevertMcuService = "open_bridge/ota/revert_mcu";
inline constexpr const char* kUpdateMcuFirmwareAction = "open_bridge/motor/ota/update_mcu";
inline constexpr const char* kUpdateMotorFirmwareAction = "open_bridge/motor/ota/update_motor";
inline constexpr const char* kUpdateImuFirmwareAction = "open_bridge/imu/ota/update";

// Fixed SHM ring capacity
inline constexpr std::size_t kShmQueueCapacity = 64;

}  // namespace open_bridge::comms

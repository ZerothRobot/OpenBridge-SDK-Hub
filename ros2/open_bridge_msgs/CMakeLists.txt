cmake_minimum_required(VERSION 3.8)
project(open_bridge_msgs)
find_package(ament_cmake REQUIRED)
find_package(audio_common_msgs REQUIRED)
find_package(rosidl_default_generators REQUIRED)
find_package(std_msgs REQUIRED)
find_package(unique_identifier_msgs REQUIRED)
rosidl_generate_interfaces(${PROJECT_NAME}
  "msg/JoyDriverState.msg" "msg/DataHeader.msg" "msg/ImuDriverState.msg" "msg/MotorDriverState.msg" "msg/MotorCommand.msg"
  "msg/SpeakerPcm.msg" "msg/AudioPlaybackState.msg" "msg/AudioDeviceStatus.msg" "msg/AudioWakeEvent.msg"
  "msg/AudioVadEvent.msg"
  "srv/MotorMaintenance.srv" "srv/GetMotorLayout.srv"
  "srv/PlayAudio.srv" "srv/Speak.srv" "srv/ControlPlayback.srv" "srv/SetSpeakerVolume.srv"
  DEPENDENCIES audio_common_msgs std_msgs unique_identifier_msgs)
ament_export_dependencies(rosidl_default_runtime)
ament_package()

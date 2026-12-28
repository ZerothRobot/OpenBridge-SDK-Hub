# The packaged example needs its default model. A customized template can use another model.
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/config/deploy.toml" _default_walk_model
     REGEX "^[ \t]*model_path[ \t]*=[ \t]*\"walk/98_01\\.onnx\"[ \t]*(#.*)?$")
if(_default_walk_model)
  install(CODE "
    if(NOT EXISTS \"${CMAKE_CURRENT_SOURCE_DIR}/models/walk/98_01.onnx\")
      message(FATAL_ERROR \"Missing models/walk/98_01.onnx. Extract the Walk model from the development assets before packaging the default example.\")
    endif()")
endif()

install(TARGETS deploy RUNTIME DESTINATION bin)
install(FILES config/deploy.toml DESTINATION share/defaults/config)
install(DIRECTORY description/ DESTINATION description FILES_MATCHING PATTERN "*.urdf" PATTERN "*.obj")
install(DIRECTORY models/ DESTINATION models)
install(PROGRAMS scripts/start_deploy.sh DESTINATION .)
install(FILES README.md DESTINATION .)
install(FILES "${OPEN_BRIDGE_SDK_ROOT}/docs/status.md" DESTINATION docs)
install(DIRECTORY "${ONNXRUNTIME_ROOT}/lib/" DESTINATION lib
  FILES_MATCHING PATTERN "libonnxruntime*.so*" PATTERN cmake EXCLUDE PATTERN pkgconfig EXCLUDE)
install(FILES "${ONNXRUNTIME_ROOT}/LICENSE" "${ONNXRUNTIME_ROOT}/ThirdPartyNotices.txt"
  DESTINATION licenses/onnxruntime)

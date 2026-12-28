set(ONNXRUNTIME_ROOT "${OPEN_BRIDGE_DEPENDENCY_ROOT}/onnxruntime" CACHE PATH "Target ONNX Runtime CPU SDK")
add_library(open_bridge_onnxruntime SHARED IMPORTED GLOBAL)
set_target_properties(open_bridge_onnxruntime PROPERTIES
  IMPORTED_LOCATION "${ONNXRUNTIME_ROOT}/lib/libonnxruntime.so"
  INTERFACE_INCLUDE_DIRECTORIES "${ONNXRUNTIME_ROOT}/include")

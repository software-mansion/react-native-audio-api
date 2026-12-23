cmake_minimum_required(VERSION 3.12.0)

include(audioapi.cmake)

add_library(react-native-audio-api SHARED)
audioapi_configure_target(react-native-audio-api "${CMAKE_SOURCE_DIR}/..")

find_package(ReactAndroid REQUIRED CONFIG)

target_include_directories(
  react-native-audio-api
  PRIVATE
    "${REACT_NATIVE_DIR}/ReactCommon"
    "${REACT_NATIVE_DIR}/ReactCommon/jsiexecutor"
    "${REACT_NATIVE_DIR}/ReactAndroid/src/main/jni/react/turbomodule"
    "${REACT_NATIVE_DIR}/ReactCommon/callinvoker"
)

target_link_libraries(react-native-audio-api
  ReactAndroid::jsi
  ReactAndroid::reactnative
)

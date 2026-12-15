# Included by NitroUI after it creates this package's static library from cpp/ and
# android/src/main/cpp/.
include("${CMAKE_CURRENT_LIST_DIR}/../shared/android/src/main/cpp/audioapi/audioapi.cmake")
audioapi_configure_target(NitroAudioAPI "${CMAKE_CURRENT_LIST_DIR}/../shared")

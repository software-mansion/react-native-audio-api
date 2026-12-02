# Included by NitroUI after it creates this package's static library target (NitroAudioAPI, from
# cpp/ and android/src/main/cpp/). Adds react-native-audio-api's shared and Android C++ from
# shared/, configured like its own android/src/main/cpp/audioapi/CMakeLists.txt.

set(NITRO_AUDIO_API_SHARED "${CMAKE_CURRENT_LIST_DIR}/../shared")
set(NITRO_AUDIO_API_COMMON "${NITRO_AUDIO_API_SHARED}/common/cpp")
set(NITRO_AUDIO_API_ANDROID "${NITRO_AUDIO_API_SHARED}/android/src/main/cpp")
set(NITRO_AUDIO_API_EXTERNAL "${NITRO_AUDIO_API_COMMON}/audioapi/external")
set(NITRO_AUDIO_API_JNI_LIBS "${NITRO_AUDIO_API_SHARED}/android/src/main/jniLibs")

file(GLOB_RECURSE NITRO_AUDIO_API_SOURCES CONFIGURE_DEPENDS
  "${NITRO_AUDIO_API_COMMON}/audioapi/*.cpp"
  "${NITRO_AUDIO_API_COMMON}/audioapi/*.c"
  "${NITRO_AUDIO_API_ANDROID}/audioapi/*.cpp"
)
list(FILTER NITRO_AUDIO_API_SOURCES EXCLUDE REGEX ".*/audioapi/external/.*")
# React Native's module and JNI_OnLoad; NitroUI registers natives through PlatformHost.cpp.
list(FILTER NITRO_AUDIO_API_SOURCES EXCLUDE REGEX ".*/android/(AudioAPIModule|OnLoad)\\.cpp$")
# Debug-only: operator new/delete overrides must not ship in Release.
list(FILTER NITRO_AUDIO_API_SOURCES EXCLUDE REGEX ".*/AudioThreadGuard\\.cpp$")
if(NOT NITRO_AUDIO_API_FFMPEG_ENABLED)
  list(FILTER NITRO_AUDIO_API_SOURCES EXCLUDE REGEX ".*/FfmpegDecoder\\.cpp$")
endif()
if(NITRO_AUDIO_API_AUDIO_RECORDER_DISABLED)
  list(FILTER NITRO_AUDIO_API_SOURCES EXCLUDE REGEX ".*/(AudioRecorderHostObject|AndroidRecorderInput)\\.cpp$")
endif()

target_sources(NitroAudioAPI PRIVATE
  ${NITRO_AUDIO_API_SOURCES}
  $<$<CONFIG:Debug>:${NITRO_AUDIO_API_COMMON}/audioapi/utils/AudioThreadGuard.cpp>
)

file(GLOB_RECURSE NITRO_AUDIO_API_DSP_SOURCES CONFIGURE_DEPENDS "${NITRO_AUDIO_API_COMMON}/audioapi/dsp/*.cpp")
set_source_files_properties(${NITRO_AUDIO_API_DSP_SOURCES} PROPERTIES COMPILE_FLAGS "-O3")
# Decoding is throughput-bound even in Debug builds.
set_source_files_properties(
  "${NITRO_AUDIO_API_COMMON}/audioapi/utils/MiniaudioImplementation.cpp"
  "${NITRO_AUDIO_API_COMMON}/audioapi/libs/miniaudio/decoders/libvorbis/miniaudio_libvorbis.c"
  "${NITRO_AUDIO_API_COMMON}/audioapi/libs/miniaudio/decoders/libopus/miniaudio_libopus.c"
  PROPERTIES COMPILE_FLAGS "-O3"
)
# AMediaDataSource (API 28) and APerformanceHint (API 33) are weak-linked and guarded.
set_source_files_properties(
  "${NITRO_AUDIO_API_ANDROID}/audioapi/android/AndroidDecoding.cpp"
  PROPERTIES COMPILE_FLAGS "-O3 -D__ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__ -Werror=unguarded-availability"
)
set_source_files_properties(
  "${NITRO_AUDIO_API_ANDROID}/audioapi/android/AndroidDecodingDataSource.cpp"
  "${NITRO_AUDIO_API_ANDROID}/audioapi/android/ThroughputHintSession.cpp"
  PROPERTIES COMPILE_FLAGS "-D__ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__ -Werror=unguarded-availability"
)
if(CMAKE_C_COMPILER_ID MATCHES "Clang")
  set_source_files_properties(
    "${NITRO_AUDIO_API_COMMON}/audioapi/dsp/r8brain/fft/pffft_double.c"
    PROPERTIES COMPILE_FLAGS "-Wno-#pragma-messages"
  )
endif()

target_include_directories(NitroAudioAPI PRIVATE
  "${CMAKE_CURRENT_LIST_DIR}/../cpp/include"
  "${NITRO_AUDIO_API_COMMON}"
  "${NITRO_AUDIO_API_ANDROID}"
)

target_compile_definitions(NitroAudioAPI PRIVATE $<$<CONFIG:Debug>:DEBUG>)
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
  target_compile_definitions(NitroAudioAPI PRIVATE HAVE_ARM_NEON_INTRINSICS=1)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64")
  target_compile_definitions(NitroAudioAPI PRIVATE HAVE_X86_SSE2=1)
endif()

if(NITRO_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED)
  target_compile_definitions(NitroAudioAPI PRIVATE
    RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED=1 MA_NO_LIBOPUS=1 MA_NO_LIBVORBIS=1)
else()
  target_include_directories(NitroAudioAPI PRIVATE
    "${NITRO_AUDIO_API_EXTERNAL}/include"
    "${NITRO_AUDIO_API_EXTERNAL}/include/opus"
    "${NITRO_AUDIO_API_EXTERNAL}/include/vorbis"
  )
  foreach(lib IN ITEMS opusfile opus ogg vorbis vorbisenc vorbisfile)
    add_library(nitro_audio_api_${lib} STATIC IMPORTED)
    set_target_properties(nitro_audio_api_${lib} PROPERTIES
      IMPORTED_LOCATION "${NITRO_AUDIO_API_EXTERNAL}/android/${ANDROID_ABI}/lib${lib}.a")
    target_link_libraries(NitroAudioAPI nitro_audio_api_${lib})
  endforeach()
endif()

if(NITRO_AUDIO_API_FFMPEG_ENABLED)
  target_compile_definitions(NitroAudioAPI PRIVATE RN_AUDIO_API_FFMPEG_ENABLED=1)
  target_include_directories(NitroAudioAPI PRIVATE "${NITRO_AUDIO_API_EXTERNAL}/include_ffmpeg")
  foreach(lib IN ITEMS avcodec avformat avutil swresample)
    add_library(nitro_audio_api_${lib} SHARED IMPORTED)
    set_target_properties(nitro_audio_api_${lib} PROPERTIES
      IMPORTED_LOCATION "${NITRO_AUDIO_API_JNI_LIBS}/${ANDROID_ABI}/lib${lib}.so")
    target_link_libraries(NitroAudioAPI nitro_audio_api_${lib})
  endforeach()
endif()

if(NITRO_AUDIO_API_AUDIO_RECORDER_DISABLED)
  target_compile_definitions(NitroAudioAPI PRIVATE RN_AUDIO_API_AUDIO_RECORDER_DISABLED=1)
endif()

find_package(oboe REQUIRED CONFIG)
find_package(fbjni REQUIRED CONFIG)
target_link_libraries(NitroAudioAPI oboe::oboe fbjni::fbjni android log mediandk z)

# Adds the audio engine's sources, compiler flags and prebuilt libraries to a target.
#
#   target  library to configure, already created with add_library()
#   root    folder that holds `common/` and `android/`
#
# Options, read from variables:
#   RN_AUDIO_API_FFMPEG_ENABLED                 compiles FfmpegDecoder.cpp and links FFmpeg
#   RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED  leaves out Opus and Vorbis
#   RN_AUDIO_API_AUDIO_RECORDER_DISABLED        leaves out the recorder sources
#
# The caller links JSI.
function(audioapi_configure_target target root)
  get_filename_component(root "${root}" ABSOLUTE)
  set(COMMON_CPP_DIR "${root}/common/cpp")
  set(ANDROID_CPP_DIR "${root}/android/src/main/cpp")
  set(EXTERNAL_DIR "${COMMON_CPP_DIR}/audioapi/external")

  # FOLLOW_SYMLINKS   also searches inside linked folders
  # RELATIVE          returns paths relative to the given folder; from absolute ones Ninja on Windows
  #                   derives object directories it cannot create
  # CONFIGURE_DEPENDS repeats the search on every build, to notice added and removed files
  file(GLOB_RECURSE SOURCES FOLLOW_SYMLINKS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${ANDROID_CPP_DIR}/audioapi/*.cpp"
    "${COMMON_CPP_DIR}/audioapi/*.cpp"
    "${COMMON_CPP_DIR}/audioapi/*.c"
  )
  file(GLOB_RECURSE DSP_SOURCES FOLLOW_SYMLINKS RELATIVE "${CMAKE_CURRENT_SOURCE_DIR}" CONFIGURE_DEPENDS
    "${COMMON_CPP_DIR}/audioapi/dsp/*.cpp"
  )

  # Debug-only, added below: operator new/delete overrides must not ship in Release.
  list(FILTER SOURCES EXCLUDE REGEX ".*AudioThreadAllocationGuard\\.cpp$")
  if(NOT RN_AUDIO_API_FFMPEG_ENABLED)
    list(FILTER SOURCES EXCLUDE REGEX ".*FfmpegDecoder\\.cpp$")
  endif()
  if(RN_AUDIO_API_AUDIO_RECORDER_DISABLED)
    list(FILTER SOURCES EXCLUDE REGEX ".*(AudioRecorderHostObject|AndroidRecorderInput)\\.cpp$")
  endif()

  target_sources(${target} PRIVATE
    ${SOURCES}
    # The allocation auditor used by BaseAudioContext::processGraph.
    $<$<CONFIG:Debug>:${COMMON_CPP_DIR}/audioapi/utils/AudioThreadAllocationGuard.cpp>
  )

  set_source_files_properties(${DSP_SOURCES} PROPERTIES COMPILE_FLAGS "-O3")
  # Decoding is throughput-bound even in Debug builds, so the in-process MiniAudio path stays
  # optimized like the MediaCodec one below.
  set_source_files_properties(
    "${COMMON_CPP_DIR}/audioapi/libs/miniaudio/MiniaudioImplementation.cpp"
    "${COMMON_CPP_DIR}/audioapi/libs/miniaudio/decoders/libvorbis/miniaudio_libvorbis.c"
    "${COMMON_CPP_DIR}/audioapi/libs/miniaudio/decoders/libopus/miniaudio_libopus.c"
    PROPERTIES COMPILE_FLAGS "-O3"
  )
  # AMediaDataSource (API 28) and APerformanceHint (API 33) are weak-linked so the library still
  # loads on older devices; calls are guarded with __builtin_available and the guard is enforced at
  # compile time. Requires NDK r26+.
  set(WEAK_SYMBOL_FLAGS "-D__ANDROID_UNAVAILABLE_SYMBOLS_ARE_WEAK__ -Werror=unguarded-availability")
  set_source_files_properties(
    "${ANDROID_CPP_DIR}/audioapi/android/decoding/AndroidDecoder.cpp"
    PROPERTIES COMPILE_FLAGS "-O3 ${WEAK_SYMBOL_FLAGS}"
  )
  set_source_files_properties(
    "${ANDROID_CPP_DIR}/audioapi/android/decoding/AndroidMemoryDataSource.cpp"
    "${ANDROID_CPP_DIR}/audioapi/android/utils/ThroughputHintSession.cpp"
    PROPERTIES COMPILE_FLAGS "${WEAK_SYMBOL_FLAGS}"
  )
  if(CMAKE_C_COMPILER_ID MATCHES "Clang")
    set_source_files_properties(
      "${COMMON_CPP_DIR}/audioapi/dsp/r8brain/fft/pffft_double.c"
      PROPERTIES COMPILE_FLAGS "-Wno-#pragma-messages"
    )
  endif()

  # PUBLIC: targets that link this one can include `<audioapi/...>` too.
  target_include_directories(${target} PUBLIC "${COMMON_CPP_DIR}" "${ANDROID_CPP_DIR}")
  target_compile_definitions(${target} PRIVATE $<$<CONFIG:Debug>:DEBUG>)

  # Lets the dsp/ vector math (VectorMath, WsolaStretcher) compile its NEON/SSE2 paths instead
  # of the scalar fallback. arm64-v8a always has NEON and x86_64 always has SSE2.
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    target_compile_definitions(${target} PRIVATE HAVE_ARM_NEON_INTRINSICS=1)
  elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    target_compile_definitions(${target} PRIVATE HAVE_X86_SSE2=1)
  endif()

  if(RN_AUDIO_API_AUDIO_RECORDER_DISABLED)
    target_compile_definitions(${target} PRIVATE RN_AUDIO_API_AUDIO_RECORDER_DISABLED=1)
  endif()

  find_package(fbjni REQUIRED CONFIG)
  find_package(oboe REQUIRED CONFIG)
  target_link_libraries(${target} fbjni::fbjni android log mediandk oboe::oboe z)

  # Third-party headers are only on the include path for the libraries that are actually linked, so
  # a build without them never depends on their presence.
  if(RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED)
    target_compile_definitions(${target} PRIVATE
      RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED=1 MA_NO_LIBOPUS=1 MA_NO_LIBVORBIS=1)
  else()
    target_include_directories(${target} PRIVATE
      "${EXTERNAL_DIR}/include" "${EXTERNAL_DIR}/include/opus" "${EXTERNAL_DIR}/include/vorbis")
    foreach(lib IN ITEMS opusfile opus ogg vorbis vorbisenc vorbisfile)
      add_library(audioapi_${lib} STATIC IMPORTED)
      set_target_properties(audioapi_${lib} PROPERTIES
        IMPORTED_LOCATION "${EXTERNAL_DIR}/android/${ANDROID_ABI}/lib${lib}.a")
      target_link_libraries(${target} audioapi_${lib})
    endforeach()
  endif()

  if(RN_AUDIO_API_FFMPEG_ENABLED)
    target_compile_definitions(${target} PRIVATE RN_AUDIO_API_FFMPEG_ENABLED=1)
    target_include_directories(${target} PRIVATE "${EXTERNAL_DIR}/include_ffmpeg")
    foreach(lib IN ITEMS avcodec avformat avutil swresample)
      add_library(audioapi_${lib} SHARED IMPORTED)
      set_target_properties(audioapi_${lib} PROPERTIES
        IMPORTED_LOCATION "${root}/android/src/main/jniLibs/${ANDROID_ABI}/lib${lib}.so")
      target_link_libraries(${target} audioapi_${lib})
    endforeach()
  endif()
endfunction()

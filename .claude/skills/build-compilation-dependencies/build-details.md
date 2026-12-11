# Build Details — CMake, Gradle & Podspec Deep Reference

> This file contains the detailed per-platform build system analysis for `CMakeLists.txt`, `android/build.gradle`, `RNAudioAPI.podspec`, and the C++ test build.
>
> For the high-level overview, prebuilt binaries, building apps, conditional flags, and common failures, see [SKILL.md](SKILL.md).

---

## Android: `build.gradle` — detailed analysis

### Feature flags (`newArchEnabled` from `gradle.properties`, build options from the app's `package.json`)

```groovy
def isNewArchitectureEnabled() {   // on unless the app sets newArchEnabled=false
  return !rootProject.hasProperty("newArchEnabled") || rootProject.getProperty("newArchEnabled") != "false"
}
def isFFmpegEnabled() {
  return booleanBuildOption("enableFFmpeg")   // app package.json "react-native-audio-api" section
}
```

### Forwarding flags to CMake

```groovy
"-DRN_AUDIO_API_FFMPEG_ENABLED=${IS_RN_AUDIO_API_FFMPEG_ENABLED}"
"-DRN_AUDIO_API_WORKLETS_ENABLED=${isWorkletsAvailable}"
"-DIS_NEW_ARCHITECTURE_ENABLED=${IS_NEW_ARCHITECTURE_ENABLED}"
```

### Forwarding flags to Kotlin via BuildConfig

```groovy
buildConfigField "boolean", "RN_AUDIO_API_FFMPEG_ENABLED", IS_RN_AUDIO_API_FFMPEG_ENABLED.toString()
buildConfigField "boolean", "RN_AUDIO_API_ENABLE_WORKLETS", "${isWorkletsAvailable}"
```

### 16KB page size alignment (Android 15+)

```groovy
packagingOptions {
  jniLibs { useLegacyPackaging = false }
}
```

### Prefab extension API

```groovy
buildFeatures {
  prefab true
  prefabPublishing true
}

prefab {
  "react-native-audio-api" {
    headers audioApiPrefabHeadersDir.absolutePath
  }
}
```

`prepareAudioApiHeadersForPrefabs` copies `audioapi/**/*.{h,hpp}` (include-only, no
excludes — same approach as react-native-worklets). `fix-prefab.gradle` makes
`prefab*ConfigurePackage` depend on `externalNativeBuild*` and touches dependents'
`prefab_config.json`.

Consumers:

```cmake
find_package(react-native-audio-api REQUIRED CONFIG)
target_link_libraries(my-ext react-native-audio-api::react-native-audio-api)
```

### Minimum RN version enforcement

Enforced in Gradle task `assertMinimalReactNativeVersionTask` (currently RN 76+).

---

## Android: `android/CMakeLists.txt` (root) — detailed analysis

Thin delegator. Sets up SIMD detection, applies Folly + React Native flags, then:

```cmake
add_subdirectory("${ANDROID_CPP_DIR}/audioapi")
```

### SIMD detection (affects DSP performance)

```cmake
if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
    set(HAVE_ARM_NEON_INTRINSICS TRUE)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    set(HAVE_X86_SSE2 TRUE)
endif()
```

**Important:** the root `android/CMakeLists.txt` only `set()`s these as CMake variables. They are turned into actual preprocessor defines in the child `src/main/cpp/audioapi/CMakeLists.txt` via `target_compile_definitions(... HAVE_ARM_NEON_INTRINSICS=1 / HAVE_X86_SSE2=1)`. If you add new `#if defined(HAVE_ARM_NEON_INTRINSICS)` code, verify the define is actually reaching the compiler on Android — it is easy to regress to scalar.

### RN version-dependent flags (workaround for RN 0.80+ flag changes)

```cmake
if(ReactAndroid_VERSION_MINOR GREATER_EQUAL 80)
  include("${REACT_NATIVE_DIR}/ReactCommon/cmake-utils/react-native-flags.cmake")
  target_compile_reactnative_options(react-native-audio-api PRIVATE)
else()
  string(APPEND CMAKE_CXX_FLAGS " -fexceptions -frtti ...")
endif()
```

---

## Android: `android/src/main/cpp/audioapi/CMakeLists.txt` — detailed analysis

Builds `react-native-audio-api` as a shared library.

### Source gathering

Uses `GLOB_RECURSE CONFIGURE_DEPENDS` — CMake will re-run automatically when files are added/removed:

```cmake
file(GLOB_RECURSE COMMON_CPP_SOURCES CONFIGURE_DEPENDS "${COMMON_CPP_DIR}/audioapi/*.cpp")
```

### FFmpeg conditional exclusion

```cmake
if(NOT RN_AUDIO_API_FFMPEG_ENABLED)   # FILTER, not REMOVE_ITEM: the list holds relative paths
  list(FILTER COMMON_CPP_SOURCES EXCLUDE REGEX ".*FfmpegDecoder\\.cpp$")
endif()
```

### DSP sources get `-O3` (always, regardless of overall build type)

```cmake
set_source_files_properties(${DSP_CPP_SOURCES} PROPERTIES COMPILE_FLAGS "-O3")
```

The glob only catches `dsp/**/*.cpp`. Header-only DSP (r8brain's `CDSPResampler`) compiles at the optimization level of the file that includes it, so a hot includer needs its own `-O3` entry. `AndroidDecoding.cpp` has one: at Debug `-O0`, decode resampling ran about 9× slower.

### Static prebuilt libs imported via `IMPORTED_LOCATION`

```cmake
foreach(lib IN ITEMS opus opusfile ogg vorbis vorbisenc vorbisfile crypto ssl)
  add_library(${lib} STATIC IMPORTED)
  set_target_properties(${lib} PROPERTIES IMPORTED_LOCATION ${EXTERNAL_DIR}/${ANDROID_ABI}/lib${lib}.a)
endforeach()
```

### FFmpeg shared libs (`.so`) in `jniLibs/` linked as shared IMPORTED

```cmake
add_library(${lib} SHARED IMPORTED)
set_target_properties(${lib} PROPERTIES IMPORTED_LOCATION ${JNI_LIBS_DIR}/${ANDROID_ABI}/lib${lib}.so)
```

### Include paths for Android (key paths)

```
common/cpp                        — for #include <audioapi/...>
android/src/main/cpp              — for Android-specific headers
external/include                  — Opus/Ogg/Vorbis/OpenSSL headers
external/include/opus             — nested Opus headers
external/include_ffmpeg           — FFmpeg headers
ReactCommon                       — JSI headers
ReactAndroid/src/main/jni/...     — TurboModule JNI headers
```

---

## iOS: `RNAudioAPI.podspec` — detailed analysis

### Subspecs split compilation

| Subspec                   | Sources                                | Special                                                |
| ------------------------- | -------------------------------------- | ------------------------------------------------------ |
| `audioapi`                | `common/cpp/audioapi/**/*.{cpp,h,hpp}` | Excludes FFmpeg sources if disabled                    |
| `audioapi/ios`            | `ios/audioapi/**/*.{mm,h}`             | ObjC++ platform layer                                  |
| `audioapi/audioapi_dsp`   | `common/cpp/audioapi/dsp/**/*.cpp`     | Compiled with `-O3`                                    |
| `audioapi/miniaudio_impl` | `utils/MiniaudioImplementation.cpp`    | Compiled as `-x objective-c++` (required by miniaudio) |

### `miniaudio_impl` workaround

miniaudio's implementation file must be compiled as Objective-C++ on iOS (it uses Apple APIs). CocoaPods can't set per-file compiler flags the same way CMake can, so it gets its own subspec with `compiler_flags = "-x objective-c++"`.

### All prebuilt binaries listed in `s.ios.vendored_frameworks`

Each library is a `<lib>.xcframework` downloaded into `external/xcframeworks/` — the
static Opus/Ogg/Vorbis ones unless `DISABLE_AUDIOAPI_STATIC_EXTERNAL_LIBS`, the dynamic FFmpeg ones
only with FFmpeg enabled. CocoaPods' `[CP] Copy XCFrameworks` picks the device / simulator /
Catalyst slice, links the static libraries normally (no `-force_load`; every symbol used is
referenced from miniaudio's decoders) and embeds + signs the FFmpeg frameworks:

```ruby
s.ios.vendored_frameworks = vendored_xcframeworks.map { |xcframework| "#{external_dir_relative}/xcframeworks/#{xcframework}" }
```

They are the same release assets `Package.swift` downloads through `binaryTarget(url:checksum:)`.
FFmpeg headers still come from `external/include_ffmpeg/` (`include_ffmpeg.zip`) for CocoaPods;
SwiftPM uses the header-only `FFmpegHeaders.xcframework` instead.

### FFmpeg link flags on the pod target

CocoaPods (1.16, `lib/cocoapods/target/build_settings.rb`) links a dynamically built pod's own
vendored static xcframeworks into the pod target (Opus/Ogg/Vorbis hold static libraries and arrive
as `-l"opus"` …), but its own vendored dynamic xcframeworks only through
`dynamic_frameworks_to_import`, which feeds the targets that depend on the pod (the app, a
dependent pod such as RNAudioWorklets), never the pod itself. The FFmpeg frameworks ship no module
maps, so clang cannot auto-link them either. A static `RNAudioAPI` never links on its own, so the
app's link resolves the symbols; under `use_frameworks! :linkage => :dynamic` the framework links
by itself and fails with undefined `_avformat_*` / `_avcodec_*` / `_swr_*`. The podspec therefore
adds the flags itself in FFmpeg builds:

```ruby
'OTHER_LDFLAGS' => "$(inherited) #{ffmpeg_ldflags}",
```

Static library and static framework builds archive the pod with libtool, which does not read
`OTHER_LDFLAGS`, so the flags only take effect in dynamic framework builds.

### Header search paths split between pod target and consumers

- `pod_target_xcconfig` — `HEADER_SEARCH_PATHS` for compiling the library itself (Boost, Folly, Yoga, external headers)
- `xcconfig` — `HEADER_SEARCH_PATHS` for app targets consuming this pod (ReactCommon, dynamic framework dirs)

### `rnaa_utils.rb` — dynamic path resolution at `pod install` time

Resolves two paths that vary per machine/monorepo layout:

1. `react_native_common_dir` — ReactCommon path relative to Pods root
2. `dynamic_frameworks_audio_api_dir` — this pod's dir relative to Pods root

These vary per machine/monorepo layout, so they're computed at install time rather than hardcoded.

`ReactCommon` is joined onto react-native's **own** directory (`File.dirname(require.resolve('react-native/package.json'))`), never `<that dir>/../react-native`: the script runs in consumers' projects under any package manager, and Yarn's pnpm linker stores the package in a folder not named `react-native` (`.store/react-native-virtual-<hash>/package`), so the sibling lookup made `pod install` fail there. The `REACT_NATIVE_NODE_MODULES_DIR` fallback accepts either react-native's directory or the `node_modules` containing it.

### System frameworks linked

```ruby
s.ios.frameworks = 'Accelerate', 'AVFoundation', 'MediaPlayer'
```

`Accelerate` enables `HAVE_ACCELERATE=1` for vDSP SIMD on iOS.

### Podfile (fabric-example)

Enables New Architecture: `ENV['RCT_NEW_ARCH_ENABLED'] = '1'` at the top. This is the only example app using the new arch — always test new features here.

The podfile resolves the minimum iOS version from RN's `min_ios_version_supported` helper — do not hardcode `14.0` in the Podfile itself.

**No hard-coded `node_modules` paths in fabric-example.** `reactNativeDir` / `codegenDir` / `cliFile` / `hermesCommand` (`android/app/build.gradle`), the `@react-native/gradle-plugin` `includeBuild` (`settings.gradle`) and `apps/common-app/scripts/dependencies.js` all resolve packages with Node, so they hold for hoisted and isolated `node_modules`. Packages that are react-native's dependencies (gradle-plugin, codegen, hermes-compiler) are resolved from react-native's location, since the app doesn't declare them. The Podfile takes react-native's path from the RN CLI (`config[:reactNativePath]` in the app target) and reuses it for the test-host target and `post_install`, so the test host must stay declared after the app target. Every target must use that same path string: under pnpm, Node's `require.resolve` returns the store path (`node_modules/.pnpm/react-native@…_<hash>/…`) while the CLI returns the app's link, and CocoaPods rejects the same pods from two different paths ("multiple dependencies with different sources"). The pbxproj sets `REACT_NATIVE_PATH` only at project level; `react_native_post_install` writes the resolved store path there, so `post_install` overwrites it with the link path to keep the hash out of the pbxproj. Targets inherit it — don't add target-level overrides. fabric-example declares every package its own JS config uses (babel preset, module-resolver, metro-config, RN CLI, `react-native-worklets` for its babel plugin) instead of relying on common-app's being hoisted.

---

## C++ Test Build — `common/cpp/test/CMakeLists.txt` — detailed analysis

### Design: completely standalone

No Gradle, no Xcode, no prebuilt Android libraries needed.

### Sources and headers resolved from the package directory

```cmake
set(PACKAGE_DIR ${CMAKE_SOURCE_DIR}/../../..)
set(REACT_NATIVE_DIR "${PACKAGE_DIR}/node_modules/react-native")
set(REACT_NATIVE_AUDIO_API_DIR "${PACKAGE_DIR}")

file(GLOB_RECURSE RNAUDIOAPI_SRC CONFIGURE_DEPENDS
  "${REACT_NATIVE_AUDIO_API_DIR}/common/cpp/audioapi/*.cpp"
)
```

Tests compile the package's own `common/cpp` sources. react-native's headers come from the package's own `node_modules/react-native`: it is a devDependency of the library, so pnpm always links it there; the repo root `node_modules` only holds the root's own dependencies. The WPT addon (`wpt_tests/CMakeLists.txt`) and both clangd CMake projects use the same package-local paths (worklets: its own `node_modules/react-native` and `react-native-worklets`).

### Excluded from tests (not relevant for unit testing)

```cmake
list(FILTER RNAUDIOAPI_SRC EXCLUDE REGEX ".*/audioapi/HostObjects/.*\\.cpp$")  # no JSI in tests
list(APPEND RNAUDIOAPI_SRC ".../HostObjects/utils/JsEnumParser.cpp")           # the one exception
list(FILTER RNAUDIOAPI_SRC EXCLUDE REGEX ".*/AudioThreadGuard\\.cpp$")         # compiled into each test executable
list(REMOVE_ITEM RNAUDIOAPI_SRC ... "FfmpegDecoder.cpp")                       # FFmpeg disabled in tests
```

`AudioContext.cpp` is compiled, but no platform player is: `test/src/core/AudioContextTest.cpp` defines a `createPlatformAudioPlayer()` that returns `nullptr`, so a test `AudioContext` can be built and destroyed but never started.

`tests_tsan` / `tests_asan` do not reuse those objects. `add_sanitized_tests` compiles a separate `rnaudioapi_<sanitizer>` and `rnaudioapi_libs_<sanitizer>` with the same `-fsanitize=` flags as the executable. Sanitizer instrumentation is per translation unit.

### Compile definitions always set in tests

```cmake
add_compile_definitions(RN_AUDIO_API_TEST=1)
add_compile_definitions(RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED=1)
add_compile_definitions(MA_NO_LIBOPUS=1)
add_compile_definitions(MA_NO_LIBVORBIS=1)
```

Directory-scoped, so the plain libraries, both sanitizer copies, and every test executable all receive them. `RN_AUDIO_API_ENABLE_WORKLETS` is not set; engine sources no longer read it.

Use `RN_AUDIO_API_TEST` in source code to conditionally compile test-only hooks.

### Google Test auto-fetched if not installed

```cmake
find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/<sha>.zip)
  FetchContent_MakeAvailable(googletest)
endif()
```

### JSI headers included for compilation

JSI headers are included from `node_modules/react-native/ReactCommon/jsi` so core audio classes that depend on JSI types can compile even without a running JS engine.

### `MockAudioEventHandlerRegistry` — test fixture boilerplate

`test/src/MockAudioEventHandlerRegistry.h` provides a Google Mock implementation of `IAudioEventHandlerRegistry`. Pass it to `OfflineAudioContext` in every test fixture:

```cpp
class MyNodeTest : public ::testing::Test {
 protected:
  std::shared_ptr<MockAudioEventHandlerRegistry> eventRegistry;
  std::shared_ptr<OfflineAudioContext> context;

  void SetUp() override {
    eventRegistry = std::make_shared<MockAudioEventHandlerRegistry>();
    context = std::make_shared<OfflineAudioContext>(
        2, 5 * sampleRate, sampleRate, eventRegistry, RuntimeRegistry{});
  }
};
```

### `TestableXxx` pattern — white-box unit testing

Expose `processNode()` and internal state for white-box unit testing (since `processNode` is `protected`):

```cpp
class TestableGainNode : public GainNode {
 public:
  explicit TestableGainNode(float sampleRate) : GainNode(sampleRate, GainOptions()) {}

  void processNode(const RenderQuantum &quantum) override {
    GainNode::processNode(quantum); // call through to real implementation
  }
};

// in a test: no context needed to render an effect node
node.processNode(test::quantumAt(/*time=*/0.0, sampleRate, FRAMES_TO_PROCESS));
```

### Adding a new test file

1. Create `test/src/core/<category>/MyNodeTest.cpp`
2. `GLOB_RECURSE test_src "src/*.cpp"` picks it up automatically — no CMakeLists edit needed.
3. To render through `processGraph`, add an `AudioDestinationNode` to the context's graph; it is the context output (`isContextOutput()`), no registration call needed. `AudioContext.cpp` is compiled, but no platform player is: `src/core/AudioContextTest.cpp` defines `createPlatformAudioPlayer()` with a fake player.

## clangd compile database: setup details

Things a fresh clone needs, all handled by the generate scripts:

- **macOS SDK.** CMake 4 no longer picks one, so both CMakeLists add
  `-isysroot $(xcrun --show-sdk-path)` as an explicit compile option (CMake's own
  `CMAKE_OSX_SYSROOT` only takes effect on a build directory's first configure).
  Without it, Homebrew clang-tidy/clangd fail every file with `'cstdint' file not found`.
  In audio-api it goes on the host targets only, never directory-wide: CMake
  de-duplicates a repeated `-isysroot`, so the iOS targets would lose their
  simulator SDK (stray path left behind) and every `.mm` fails on UIKit.
- **FFmpeg headers.** `FfmpegDecoder.h` includes `libav*`; audio-api's script runs
  `download-prebuilt-binaries.sh headers` (only `include_ffmpeg.zip`).
- **Worklets codegen and glog.** Worklets' script runs React Native codegen
  (`generate-codegen-artifacts.js --source library`) into its build directory for
  `rnaudioworkletsJSI.h`, and the target defines `REACT_NATIVE_PRODUCTION` so
  `react_native_assert.h` does not include glog (Pods only).
  `NativeAudioWorkletsModule.cpp` still needs folly (Pods/Gradle only), so
  `lint:cpp` takes it from the example app's Gradle database (after an Android build).

The iOS half reuses whatever `pod install` resolved for `apps/fabric-example`,
reading **both** `HEADER_SEARCH_PATHS` and `FRAMEWORK_SEARCH_PATHS` out of
`Pods/Target Support Files/Pods-FabricExample/Pods-FabricExample.debug.xcconfig`.

Framework search paths matter because React-Core ships prebuilt as
`React.xcframework` since RN 0.87: `#import <React/RCTBridgeModule.h>` resolves
via `-F`, not `-I`, so an `-I`-only database fails every `.mm` that imports
React. Xcode's own `-F` points at `PODS_XCFRAMEWORKS_BUILD_DIR`, which only
exists after Xcode has unpacked the slices — the CMakeLists globs the
`ios-*simulator*` slices inside the `.xcframework` bundles instead, so a bare
`pod install` suffices.

To check the database rather than guessing at clangd, replay an entry directly:

```bash
python3 -c "
import json,shlex,subprocess
e=[x for x in json.load(open('compile_commands.json')) if x['file'].endswith('ios/AudioAPIModule.mm')][0]
toks=[t for t in shlex.split(e['command']) if t!='-c']
subprocess.run(toks[:toks.index('-o')]+toks[toks.index('-o')+2:]+['-fsyntax-only'], cwd=e['directory'])
"
```

If that reproduces the error, the editor's LSP setup is not the cause: check the source
file and the flags in that entry.

## What `clang-tidy.sh` lints and reports

- **Staged mode** (`CHECK_SCOPE=staged`, set by the pre-commit hook). clang-tidy
  analyses each `.cpp`/`.mm` with what it includes and its flags, and nothing else,
  so a staged source file can change only its own results: only those files are
  linted. A staged header, `.clang-tidy`, `scripts/clang-tidy.sh` or clangd
  `CMakeLists.txt` is input to every file, so it means a full run of the package.
  Nothing C++ staged: the script exits before touching any database. This relies
  on no source file including another (`#include "X.cpp"`); keep it that way.
- **Translation units only.** A header is analysed inside every file that includes
  it, and `HeaderFilterRegex` only decides whose warnings are shown, so a header's
  own database entry analysed it once more for nothing. The script skips header
  entries except a short list of headers no file of their package includes
  (`standalone_headers`: `StableAPI.h`, `Benchmark.hpp`). Add a header there only
  if no `.cpp`/`.mm` includes it; one included only by Android or iOS code is linted
  with that platform's database.
- **A file that does not compile also yields bogus check errors.** clang-tidy keeps
  analysing the half-built AST, so a `.mm` without its Pods headers reported e.g.
  `modernize-use-equals-default` in `NodeOptions.h`, which a complete database does
  not. Fix the database before acting on check errors from such a run.
- **Stale databases.** A database older than `node_modules/.pnpm/lock.yaml`
  (rewritten only by an install that changes dependencies) can name
  `node_modules/.pnpm/<name>@<version>_<hash>/` include folders that are gone: the
  clangd one stops the run (`pnpm setup:clangd`), a Gradle one is skipped with a
  warning to rebuild the example app for Android.
- **Files that do not compile** (`clang-diagnostic-error`) are listed apart from
  check errors, grouped by the database they came from: a missing header almost
  always means the database, not the code, is wrong.

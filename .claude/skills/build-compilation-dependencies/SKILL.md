---
name: build-compilation-dependencies
description: >
  Build files and dependency rules of react-native-audio-api: Android CMake + Gradle, the podspec,
  SwiftPM Package.swift, prebuilt binaries, the standalone C++ test build, and the pnpm workspace /
  catalog. Use when adding source files or dependencies, changing a build file, publishing or
  bumping prebuilt binaries, or debugging build errors in those files. Trigger phrases:
  "add source file", "CMakeLists", "podspec", "build.gradle", "Package.swift", "SwiftPM",
  "prebuilt binaries", "undefined symbol", "SIMD", "C++ tests", "pnpm catalog",
  "add a dependency", "bump a dependency", "undeclared dependency".
---

# Builds and dependencies

Build files: `android/build.gradle` + `android/audioapi.gradle` (build options, dependencies,
prebuilts), `android/CMakeLists.txt` (flags) + `android/src/main/cpp/audioapi/audioapi.cmake`
(sources, defines, prebuilts), where nitro-audio-api builds with both `audioapi.*` files too,
`RNAudioAPI.podspec`, `Package.swift` (nitro-audio-api has its own),
`common/cpp/test/CMakeLists.txt`; prebuilt libraries come from
`scripts/download-prebuilt-binaries.sh`. Sources are globbed, so a new `.cpp` under
`common/cpp/audioapi` needs no build-file edit, except one that includes libav headers: builds
without FFmpeg exclude only `FfmpegDecoder.cpp` (in all six build files, the WPT build's
`wpt_tests/CMakeLists.txt` included), so guard it with `RN_AUDIO_API_FFMPEG_ENABLED` or add it to
those exclusions. The extension ABI is described in
`common/cpp/audioapi/compatibility/EXTENSION_API.md`.

## Dependencies

- Fix an undeclared import in the importing package, never by adding it to the root.
- A dependency used by one workspace stays a literal range; a `catalog:` entry signals that its
  users move in lockstep.
- TypeScript is 7, which has no JS API: no `ts.transpileModule`, no typescript-eslint (lint is
  oxlint).
- Release packing stays `npm pack` (yarn pack dropped files and exec bits).
- RN's transitive Android dependencies (e.g. Fresco) are usable without declaring them; check
  ReactAndroid before adding one.

## Prebuilt binaries

- Never replace a published release asset in place: SwiftPM pins a checksum per URL and the
  download script skips archives already stamped with the tag. Publish a new tag.
- Run one download per package folder at a time: concurrent iOS and Android builds fail each
  other.
- The SwiftPM manifest cache ignores files the manifest reads (the app's `package.json` build
  options): bust it when testing option changes. Verify SwiftPM changes in throwaway apps on the
  oldest and newest supported RN.

## C++ compilation

- Android source lists hold relative paths: exclude with `list(FILTER ... EXCLUDE REGEX)`, not
  `REMOVE_ITEM`.
- SIMD paths need `HAVE_ARM_NEON_INTRINSICS` / `HAVE_X86_SSE2` / `HAVE_ACCELERATE` as compiler
  defines; a CMake variable alone silently builds scalar.
- A hot includer of header-only r8brain needs its own `-O3`.
- JSI internals keep distinct names (`HostObject`, `RuntimeBound`) so they don't
  clash with react-native-skia headers.
- The engine never includes a platform header (`<audioapi/android/...>`, `<audioapi/ios/...>`). It
  declares what it needs (`createPlatformDecoder()`, `createPlatformAudioPlayer()`) and each
  platform defines it. The codec and file ones also need a desktop definition, in
  `test/src/DesktopPlatform.cpp`, shared with the WPT addon.

## Test build

- Missing HostObject in tests: add its `.cpp` to the test CMake's exceptions instead of a stub or
  test double. An undefined `jsi` symbol means a missing runtime source, never a stub.
- Coverage: Homebrew clang with `xcrun llvm-profdata` mismatches the raw profile version; use
  `/usr/bin/clang` and delete `build-coverage`.

## clang-tidy

- Fix "files that do not compile" first: clang-tidy keeps analysing the half-built AST, so such a
  file also reports check errors that a complete compile database does not.
- Never `#include` a `.cpp`/`.mm` from another (the `ios/spm` wrappers do, and are not linted): the
  pre-commit hook lints a staged source file alone, on the assumption that nothing else depends on
  it.

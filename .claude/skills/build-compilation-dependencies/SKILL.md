---
name: build-compilation-dependencies
description: >
  Build systems and dependencies of react-native-audio-api: Android CMake + Gradle, the CocoaPods
  podspec, SwiftPM Package.swift, prebuilt external libraries, the standalone C++ test build, and
  pnpm workspace / catalog rules. Use when adding source files or dependencies, changing a build
  file, or debugging compile, link or SwiftPM errors. Trigger phrases: "add source file",
  "CMakeLists", "podspec", "build.gradle", "prebuilt binaries", "FFmpeg", "pod install",
  "compile error", "undefined symbol", "SIMD", "C++ tests", "include path", "link error",
  "pnpm catalog", "catalog:", "add a dependency", "bump a dependency", "undeclared dependency",
  "Package.swift", "SwiftPM", "Swift Package Manager".
---

# Builds and dependencies

Build files: `android/CMakeLists.txt` + `android/build.gradle`, `RNAudioAPI.podspec`,
`Package.swift`, `common/cpp/test/CMakeLists.txt`; prebuilt libraries come from
`scripts/download-prebuilt-binaries.sh`. Sources are globbed, so a new `.cpp` under
`common/cpp/audioapi` needs no build-file edit. The extension ABI is described in
`common/cpp/audioapi/compatibility/EXTENSION_API.md`.

## Dependencies (pnpm)

- Every package declares what it imports. Fix an undeclared import in the importing package,
  never by adding it to the root (#1267 shipped a broken 0.13.3 that way).
- A dependency used by one workspace stays a literal range; a `catalog:` entry signals that its
  users move in lockstep.
- TypeScript 7 has no JS API: no `ts.transpileModule`, and linting is oxlint, not typescript-eslint.
- oxlint JS plugins resolve from the config file's own directory: install the plugin in that
  package.
- Release packing stays `npm pack` (yarn pack dropped files and exec bits).
- RN's transitive Android dependencies (e.g. Fresco) are usable without declaring them; check
  ReactAndroid before adding one.

## Prebuilt binaries

- Never replace a published release asset in place: SwiftPM and the download script pin a
  checksum per URL. Publish a new tag.
- Test unpublished assets with `binaryTarget(path:)` and `npm install --ignore-scripts`.
- Only one download may run per package folder: concurrent iOS and Android builds clobber each
  other (known, left unfixed).
- The SwiftPM manifest cache ignores files the manifest reads: bust it when testing option changes.
  Verify SwiftPM changes in throwaway apps on the oldest and newest supported RN.

## C++ compilation

- CMake: `list(FILTER ... EXCLUDE REGEX)`, not `REMOVE_ITEM` (the list holds relative paths).
- SIMD variables become defines only in child CMake scopes: confirm the define reaches the
  compiler, or the code silently builds scalar.
- Header-only DSP (r8brain) compiles at its includer's `-O` level: a hot includer needs its own
  `-O3`.
- Our JSI internals use distinct names (`RuntimeInstanceCache`, `RuntimeObserver`) to avoid
  clashing with react-native-skia headers.
- A platform selector header names only the platform type; the library choice belongs in the
  factory.
- Mirrored enums (`scripts/check-enum-sync.sh`): after a reorder, reinstall the app; a JS reload
  is not enough.

## Test build

- Missing HostObject in tests: add its `.cpp` to the test CMake's exceptions instead of a stub or
  test double. An undefined `jsi` symbol means a missing runtime source, never a stub.
- Sanitizer binaries must compile every engine TU instrumented; an uninstrumented engine library
  yields TSan false races.
- Coverage: Homebrew clang with `xcrun llvm-profdata` mismatches the raw profile version; use
  `/usr/bin/clang` and delete `build-coverage`.
- iOS XCTest "undefined symbol": the host app only links static-library members it references.
- To check a compile database entry, replay it with `-fsyntax-only`.

## CocoaPods

- A pod's own dynamic xcframeworks link only into its dependents; libtool ignores
  `OTHER_LDFLAGS`.
- `apps/fabric-example` must not hard-code `node_modules` paths: one RN path string for all
  targets.

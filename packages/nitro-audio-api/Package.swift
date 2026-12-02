// swift-tools-version: 6.4

import Foundation
import PackageDescription

// NitroUI evaluates this manifest from the app's `.nitro/native/<wrapper>/`, next to links to this
// package's top-level directories. It compiles react-native-audio-api's shared C++ and iOS sources
// (`shared/`) together with this package's Nitro HybridObjects.

let name = "NitroAudioAPI"
let generated = "nitrogen/generated"
let packageDirectory = Context.packageDirectory
let npmPackageName = "nitro-audio-api"

// Prebuilt libraries, one zipped xcframework per library. Keep in sync with
// react-native-audio-api's Package.swift and scripts/download-prebuilt-binaries.sh.
let prebuiltBinariesTag = "v5.0.0"
let prebuiltBinariesURL =
  "https://github.com/software-mansion-labs/rn-audio-libs/releases/download/\(prebuiltBinariesTag)"
let staticExternalLibChecksums: KeyValuePairs = [
  "libopusfile": "f3a421f51c9cb317981cf75e60595280eb59033283ddaa1dc64da515f0a49d3d",
  "libopus": "791b19106e8e43c46e35fd29bbf3a23a5bdaa717f2ba53bd40889a0b68d57a9c",
  "libogg": "3e0113d1d7d31103479b317f58f14369ea560cf5dd78de7bf0a4a3b7439b90f7",
  "libvorbis": "8f6a77bc683d8a491a79c2dc2b91c3ac23d655e06d0b5693a399364df741ccbf",
  "libvorbisenc": "d4477f7ca8fd546f5eaa23329b6f3425871798caaf34e4e59f29a844f89854d2",
  "libvorbisfile": "04b62f2a52158f9725bd570b1521d265ef9777d3bc8525e8a25b7ca683cb6e18",
]
let ffmpegChecksums: KeyValuePairs = [
  "libavcodec": "2a9a4cfa36173729d35f87fbc3ca289bd8273e307e4b0b2a9b5df87812bf13fd",
  "libavformat": "a4d3c83752be1c5e9b81173d1ad4422b3366b37e21200c79c68df932fb0069bd",
  "libavutil": "2bef1fd43b934dd873efeca1f48183cd5e7158a63269e8280a4435c31ded033e",
  "libswresample": "1c79fed39eae639f0c76c18e922ddc6980ca53dc5816bc305624645a0e7a6bd6",
  "FFmpegHeaders": "d37a50aae9b94239fb295e274a04d1e4e4dfb2f56680316250a403c3eb0365f8",
]

func readJSONObject(at url: URL) -> [String: Any]? {
  guard let data = try? Data(contentsOf: url) else { return nil }
  return (try? JSONSerialization.jsonObject(with: data)) as? [String: Any]
}

/// The build options: the `"nitro-audio-api"` section of the nearest app package.json above this
/// manifest, e.g. `"nitro-audio-api": { "enableFFmpeg": true, "disableStaticExternalLibs": false,
/// "disableAudioRecorder": false }`. The wrapper directory sits inside the app, so walking up
/// reaches it.
func readAppConfiguration() -> [String: Any] {
  var directory = URL(fileURLWithPath: packageDirectory).deletingLastPathComponent()
  while directory.path != "/" {
    let packageJSON = readJSONObject(at: directory.appendingPathComponent("package.json"))
    if let packageJSON, packageJSON["name"] as? String != npmPackageName,
      let configuration = packageJSON[npmPackageName] as? [String: Any]
    {
      return configuration
    }
    directory.deleteLastPathComponent()
  }
  return [:]
}

/// `false` when the key is absent. Any value other than a JSON boolean stops resolution: an option
/// that is silently ignored would build the wrong configuration.
func booleanOption(_ key: String, in configuration: [String: Any]) -> Bool {
  guard let value = configuration[key] else { return false }
  if let number = value as? NSNumber, CFGetTypeID(number) == CFBooleanGetTypeID() {
    return number.boolValue
  }
  let shownValue = value is String ? "the string \"\(value)\"" : "\(value)"
  fatalError("[nitro-audio-api] \"\(key)\" must be true or false, got \(shownValue)")
}

func prebuiltBinaryTargets(_ checksums: KeyValuePairs<String, String>) -> [Target] {
  checksums.map { name, checksum in
    .binaryTarget(
      name: name, url: "\(prebuiltBinariesURL)/\(name).xcframework.zip", checksum: checksum)
  }
}

let appConfiguration = readAppConfiguration()
let isFFmpegEnabled = booleanOption("enableFFmpeg", in: appConfiguration)
let areStaticExternalLibsDisabled = booleanOption("disableStaticExternalLibs", in: appConfiguration)
let isAudioRecorderDisabled = booleanOption("disableAudioRecorder", in: appConfiguration)

let sources = [
  "cpp",
  "apple",
  "\(generated)/shared/c++",
  "\(generated)/apple/c++",
  "\(generated)/apple/\(name)Autolinking.cpp",
  "shared/common/cpp/audioapi",
  "shared/ios/audioapi",
  "shared/ios/spm/sources",
]

var excludedInsideSources = [
  "apple/dsp-include",
  // Compiled by the -O3 target below.
  "shared/common/cpp/audioapi/dsp",
  "shared/common/cpp/audioapi/external",
  "shared/common/cpp/audioapi/compatibility/EXTENSION_API.md",
  "shared/common/cpp/audioapi/core/utils/graph/README.md",
  "shared/common/cpp/audioapi/libs/ffmpeg/relinking.md",
  // Compiled through the wrappers in shared/ios/spm/sources.
  "shared/common/cpp/audioapi/utils/MiniaudioImplementation.cpp",
  "shared/common/cpp/audioapi/utils/AudioThreadGuard.cpp",
  // React Native's module.
  "shared/ios/audioapi/ios/AudioAPIModule.h",
  "shared/ios/audioapi/ios/AudioAPIModule.mm",
]

var headerSearchPaths = [
  "cpp/include",
  "apple",
  "\(generated)/shared/c++/include",
  "shared/common/cpp",
  "shared/ios",
  "shared/common/cpp/audioapi/external/include",
]
var defines: [(name: String, value: String)] = [("HAVE_ACCELERATE", "1")]
var binaryTargets: [Target] = []

if areStaticExternalLibsDisabled {
  defines += [
    ("RN_AUDIO_API_STATIC_EXTERNAL_LIBS_DISABLED", "1"),
    ("MA_NO_LIBOPUS", "1"),
    ("MA_NO_LIBVORBIS", "1"),
  ]
} else {
  headerSearchPaths += [
    "shared/common/cpp/audioapi/external/include/opus",
    "shared/common/cpp/audioapi/external/include/vorbis",
  ]
  binaryTargets += prebuiltBinaryTargets(staticExternalLibChecksums)
}

if isAudioRecorderDisabled {
  defines.append(("RN_AUDIO_API_AUDIO_RECORDER_DISABLED", "1"))
  excludedInsideSources += [
    "shared/common/cpp/audioapi/HostObjects/inputs/AudioRecorderHostObject.cpp",
    "shared/ios/audioapi/ios/core/IOSRecorderInput.mm",
  ]
}

if isFFmpegEnabled {
  defines.append(("RN_AUDIO_API_FFMPEG_ENABLED", "1"))
  binaryTargets += prebuiltBinaryTargets(ffmpegChecksums)
} else {
  excludedInsideSources.append("shared/common/cpp/audioapi/decoding/backends/FfmpegDecoder.cpp")
}

let cSettings: [CSetting] =
  headerSearchPaths.map { .headerSearchPath($0) } + defines.map { .define($0.name, to: $0.value) } + [
    .define("DEBUG", to: "1", .when(configuration: .debug)),
    .define("NDEBUG", .when(configuration: .release)),
  ]
let cxxSettings: [CXXSetting] =
  headerSearchPaths.map { .headerSearchPath($0) } + defines.map { .define($0.name, to: $0.value) } + [
    .define("DEBUG", to: "1", .when(configuration: .debug)),
    .define("NDEBUG", .when(configuration: .release)),
    .disableWarning("nullability-extension"),
  ]
let nitroModules: Target.Dependency = .product(name: "NitroModules", package: "nitro-core")

let package = Package(
  name: name,
  platforms: [.iOS(.v16)],
  products: [.library(name: name, targets: [name])],
  dependencies: [.package(path: "../nitro-core")],
  targets: [
    .target(
      name: name,
      dependencies: [nitroModules, .target(name: "\(name)DSP")]
        + binaryTargets.map { .target(name: $0.name) },
      path: ".",
      exclude: excludes(keeping: sources) + excludedInsideSources,
      sources: sources,
      publicHeadersPath: "\(generated)/apple/c++/include",
      cSettings: cSettings,
      cxxSettings: cxxSettings,
      linkerSettings: [
        .linkedFramework("Accelerate"),
        .linkedFramework("AVFoundation"),
        .linkedFramework("AudioToolbox"),
        .linkedFramework("CoreGraphics"),
        .linkedFramework("Foundation"),
        .linkedFramework("ImageIO"),
        .linkedFramework("MediaPlayer"),
        .linkedFramework("UIKit"),
      ]
    ),
    // The DSP sources build with -O3 in every configuration, as in react-native-audio-api;
    // SwiftPM has no per-file flags, so they get their own target.
    .target(
      name: "\(name)DSP",
      // Its headers include JSI, which NitroModules provides.
      dependencies: [nitroModules],
      path: ".",
      exclude: excludes(keeping: ["shared/common/cpp/audioapi/dsp", "apple/dsp-include"]) + [
        "shared/common/cpp/audioapi/dsp/r8brain/CDSPHBDownsampler.inc",
        "shared/common/cpp/audioapi/dsp/r8brain/CDSPHBUpsampler.inc",
      ],
      sources: ["shared/common/cpp/audioapi/dsp"],
      publicHeadersPath: "apple/dsp-include",
      cSettings: cSettings + [.unsafeFlags(["-O3"])],
      cxxSettings: cxxSettings + [.unsafeFlags(["-O3"])],
      linkerSettings: [.linkedFramework("Accelerate")]
    ),
  ] + binaryTargets,
  cxxLanguageStandard: .cxx20
)

/// Every path under the package that is neither one of `sources` nor a parent of one, so SwiftPM
/// treats nothing else (Android, JS, generated Swift, ...) as a source or resource.
func excludes(keeping sources: [String]) -> [String] {
  var parents: Set<String> = [""]
  for source in sources {
    var components = source.split(separator: "/").dropLast()
    while !components.isEmpty {
      parents.insert(components.joined(separator: "/"))
      components = components.dropLast()
    }
  }
  let root = URL(fileURLWithPath: packageDirectory)
  return parents.sorted().flatMap { parent in
    let entries =
      (try? FileManager.default.contentsOfDirectory(
        atPath: root.appendingPathComponent(parent).path)) ?? []
    return entries.sorted().compactMap { entry in
      let entryPath = parent.isEmpty ? entry : "\(parent)/\(entry)"
      return entry.hasPrefix(".") || sources.contains(entryPath) || parents.contains(entryPath)
        ? nil : entryPath
    }
  }
}

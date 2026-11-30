<img src="./assets/react-native-audio-api-gh-cover.png?v0.0.1" alt="React Native Audio API" width="100%">

[![Ad](https://swm-delivery.com/www/images/zone-gh-react-native-audio-api-1?n=1)](https://swm-delivery.com/www/delivery/ck-slug.php?zoneid=zone-gh-react-native-audio-api-1&n=1)
[![Ad](https://swm-delivery.com/www/images/zone-gh-react-native-audio-api-2?n=1)](https://swm-delivery.com/www/delivery/ck-slug.php?zoneid=zone-gh-react-native-audio-api-2&n=1)
[![Ad](https://swm-delivery.com/www/images/zone-gh-react-native-audio-api-3?n=1)](https://swm-delivery.com/www/delivery/ck-slug.php?zoneid=zone-gh-react-native-audio-api-3&n=1)

### High-performance audio engine for React Native based on web audio api specification

[![NPM latest](https://img.shields.io/npm/v/react-native-audio-api/latest)](https://www.npmjs.com/package/react-native-audio-api)
[![NPM nightly](https://img.shields.io/npm/v/react-native-audio-api/audio-api-nightly)](https://www.npmjs.com/package/react-native-audio-api?activeTab=versions)
<br />
[![github ci](https://github.com/software-mansion/react-native-audio-api/actions/workflows/ci.yml/badge.svg)](https://github.com/software-mansion/react-native-audio-api/actions/workflows/ci.yml)
[![Audio Api tests](https://github.com/software-mansion/react-native-audio-api/actions/workflows/tests.yml/badge.svg)](https://github.com/software-mansion/react-native-audio-api/actions/workflows/tests.yml)

`react-native-audio-api` provides system for controlling audio in React Native environment compatible with Web Audio API specification,
allowing developers to generate and modify audio in exact same way it is possible in browsers.

## Installation

check out the [Getting Started](https://docs.swmansion.com/react-native-audio-api/docs/fundamentals/getting-started) section of our documentation for detailed instructions!

## Roadmap

### Planned

### <img src="https://img.shields.io/badge/Coming_in-x.x.x-orange" />

- **DynamicCompressorNode 〽️**<br />
  Reduce the volume of loud sounds and boost quieter nodes to balance the audio signal, avoid clipping or distorted sounds

- **MIDI support 🎸**<br />
  Complementary lib for react-native-audio-api, that will allow to communicate with MIDI devices or read/write MIDI files.

- **Noise Cancellation 🦇**<br />
  System-based active noise and echo cancellation support

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/1.0.0"><img src="https://img.shields.io/badge/Released_in-1.0.0-green" /></a>

- **Spatial Audio 🛢️**<br />
  Place sounds in 3D space with `PannerNode` and `AudioListener`.

- **Channel Splitter & Merger Nodes 🔀**<br />
  Split a multichannel signal into separate channels, process them individually and merge them back.

- **Recording encoders 🗜️**<br />
  Record straight to compressed formats, including Opus and crash-recoverable ADTS AAC.

- **Full-duplex voice 🗣️**<br />
  Record and play at the same time for voice chat and AI assistants, with communication sessions and input device selection on Android.

- **Audio Worklets as a separate package 🐎**<br />
  `react-native-audio-worklets` runs JS worklets on the audio thread and streams audio snapshots to the UI thread.

- **Web Audio API conformance ✅**<br />
  The engine is tested against the Web Platform Tests suite, and the results are published in the docs.

- **Swift Package Manager support 📦**<br />
  Install on iOS through SwiftPM as well as CocoaPods.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.13.0"><img src="https://img.shields.io/badge/Released_in-0.13.0-green" /></a>

- **Media Element Audio Source Node 📺**<br />
  Route the `<Audio>` tag into the audio graph and process it like any other source.

- **Remote URL playback 🌐**<br />
  Play audio files straight from a URL.

- **Audio file concatenation ✂️**<br />
  Join several audio files into one.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.12.0"><img src="https://img.shields.io/badge/Released_in-0.12.0-green" /></a>

- **Audio tag 🏷️**<br />
  Simple ability to play and buffer audio, with all of the most commonly used functions, same as on the web, without the need to create and manipulate an audio graph.

- **Recording rotation 🎤**<br />
  Ability to chunk your recording into smaller files, increasing resilience to unpredictable events.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.11.0"><img src="https://img.shields.io/badge/Released_in-0.11.0-green" /></a>

- **Recording to file 📼**<br />
  Fully customizable recording to a file. Choose a file format, quality and other parameters. Fully integrated with the audio graph.

- **Playback and recording notification system 🔔**<br />
  Control playback and recording from the notification center / lock screen and create custom notification layouts.

- **Wave Shaper Node 🎸**<br />
  Create custom nonlinear distortion effects. No need to buy guitar pedals anymore!

- **IIR Filter Node 🧪**<br />
  Implement custom digital filters using feedforward and feedback coefficients.

See more in [Changelog](./ghdocs/changelog.md)

## Web Audio API Specification Coverage

Our current coverage of Web Audio API specification can be found here: [Web Audio API coverage](https://docs.swmansion.com/react-native-audio-api/docs/other/web-audio-api-coverage).

## Examples

The source code for the example application is under the [`/apps/common-app`](./apps/common-app/) directory. If you want to play with the API but don't feel like trying it on a real app, you can run the example project. Check [Example README](./apps/fabric-example/README.md) for installation instructions.

## Your feedback

We are open to new ideas and general feedback. If you want to share your opinion about `react-native-audio-api` or have some thoughts about how it could be further developed, don't hesitate to create an issue or contact the maintainers directly.

## License

react-native-audio-api library is licensed under [The MIT License](./LICENSE). Some of the source code uses implementation directly copied from Webkit, and builds that opt into FFmpeg link FFmpeg binaries. Copyrights are held by respective organizations, check [THIRD_PARTY](./THIRD_PARTY.md) file for further details.

## Credits

This project has been built and is maintained thanks to the support from [Software Mansion](https://swmansion.com)

[![swm](https://logo.swmansion.com/logo?color=white&variant=desktop&width=150&tag=react-native-reanimated-github 'Software Mansion')](https://swmansion.com)

## Community Discord

<a href="https://discord.swmansion.com" target="_blank" rel="noopener noreferrer">Join the Software Mansion Community Discord</a> to chat about React Native Audio API or other Software Mansion libraries.

## react-native-audio-api is created by Software Mansion

Since 2012 [Software Mansion](https://swmansion.com) is a software agency with experience in building web and mobile apps. We are Core React Native Contributors and experts in dealing with all kinds of React Native issues. We can help you build your next dream product – [Hire us](https://swmansion.com/contact/projects?utm_source=audioapi&utm_medium=readme).

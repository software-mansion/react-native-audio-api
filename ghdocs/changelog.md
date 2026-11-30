## Change log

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

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.10.0"><img src="https://img.shields.io/badge/Released_in-0.10.0-green" /></a>

- **Decoding and utility modules 🔧**<br />
  Decode and modify audio data without the need to create AudioContext first through a set of utility classes

- **Convolver Node 🐐**<br />
  Realistic reverb and spatial effects in the browser by applying impulse responses. It makes audio sound like it’s being played in real spaces, from small rooms to cathedrals, or through hardware like amps and speakers

- **JS Audio Worklets V2 🐎**<br />
  Customize the process pipeline with JS functions running on audio thread.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.9.0"><img src="https://img.shields.io/badge/Released_in-0.9.0-green" /></a>

- **JS Audio Worklets V1 🐎**<br />
  Receive events and data callbacks from audio thread to synchronize with UI on UI thread.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.8.0"><img src="https://img.shields.io/badge/Released_in-0.8.0-green" /></a>

- **Decoding support for m4a/mp4/aac/ogg/opus 📁** <br />
  Decode m4a/mp4/aac/ogg/opus audio files, allowing for playback of these formats in the audio graph.

- **HLS streaming support** 🌊 <br />
  Stream audio from HLS sources, allowing for playback of live audio streams or pre-recorded audio files.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.7.0"><img src="https://img.shields.io/badge/Released_in-0.7.0-green" /></a>

- **Microphone support 🎙️** <br />
  Grab audio data from device microphone or connected device, connect it to the audio graph or stream through the internet.

- **Custom Audio Processor ⚙️** <br />
  Write your own processing AudioNode.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.6.0"><img src="https://img.shields.io/badge/Released_in-0.6.0-green" /></a>

- **System configuration 🛠️** <br />
  Full control of system audio settings, remote controls, lock screen integration and most importantly configurable background modes.

- **Connect audio param 🤞** <br />
  Connect Audio nodes to audio params, which will allow for powerful and efficient modulation of audio parameters, creating effects like tremolo, vibrato or complex envelope followers.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.5.0"><img src="https://img.shields.io/badge/Released_in-0.5.0-green" /></a>

- **Pitch correction, extending the web 💥** <br />
  Modify playback speed without affecting pitch of the sound.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.4.0"><img src="https://img.shields.io/badge/Released_in-0.4.0-green" /></a>

- **Analyser Node 🌊** <br />
  Draw, animate or simply debug audio data in time or frequency domain.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.3.2"><img src="https://img.shields.io/badge/Released_in-0.3.2-green" /></a>

- **Audio Files 🎸** <br />
  Local and remote audio file resources: MP3, WAV, FLAC.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.2.0"><img src="https://img.shields.io/badge/Released_in-0.2.0-green" /></a>

- **Graph Processing 🛎️** <br />
  Multi-channel audio processing, audio-graph route optimizations, improved react-native layer for managing audio nodes.

### <a href="https://github.com/software-mansion/react-native-audio-api/releases/tag/0.1.0"><img src="https://img.shields.io/badge/Released_in-0.1.0-green" /></a>

- **Sound synthesis and system audio 🐣** <br />
  Devices audio engines and threads, basic nodes for sound synthesis, simple effects and audio graph implementation.

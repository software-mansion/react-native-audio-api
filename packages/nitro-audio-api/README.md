# nitro-audio-api

[react-native-audio-api](https://github.com/software-mansion/react-native-audio-api)'s Web Audio API engine for [NitroUI](https://www.npmjs.com/package/nitro-ui-cli) apps. Same engine, same JavaScript API (`AudioContext`, nodes, `AudioRecorder`, `AudioManager`, notifications); the version matches the react-native-audio-api release it is built from.

```sh
bun add nitro-audio-api
bun run nitro-ui prepare
```

```ts
import { AudioContext } from 'nitro-audio-api';

const context = new AudioContext();
const oscillator = context.createOscillator();
oscillator.connect(context.destination);
oscillator.start();
```

Importing the package installs the engine into the JavaScript runtime. The React hooks (`useAudioInput`, `useSystemVolume`) are exported too; the React components (`<Audio>`, `<AudioControls>`) are React Native only.

## Build options

Set them in the app's `package.json`, then rebuild. All default to `false`.

```json
{
  "nitro-audio-api": {
    "enableFFmpeg": true,
    "disableStaticExternalLibs": false,
    "disableAudioRecorder": false
  }
}
```

- `enableFFmpeg`: lets `getAudioDuration` read remote URLs. `decodeAudioData` handles them without it. Adds the FFmpeg libraries to the app.
- `disableStaticExternalLibs`: leaves out Opus and Vorbis (Ogg) support.
- `disableAudioRecorder`: leaves out `AudioRecorder` and the microphone code.

The prebuilt libraries download during the build: SwiftPM binary targets on iOS, a Gradle task on Android.

## iOS setup

Add to the app's `Info.plist`:

- `NSMicrophoneUsageDescription`, when recording.
- `audio` in `UIBackgroundModes`, to keep playing or recording in the background.

## Android setup

Playback and recording notifications run a foreground service that NitroUI apps declare themselves, since the app owns its manifest. Add to `android/app/src/main/AndroidManifest.xml`:

```xml
<manifest xmlns:android="http://schemas.android.com/apk/res/android">
  <uses-permission android:name="android.permission.FOREGROUND_SERVICE" />
  <uses-permission android:name="android.permission.FOREGROUND_SERVICE_MEDIA_PLAYBACK" />
  <uses-permission android:name="android.permission.POST_NOTIFICATIONS" />
  <!-- Recording only: -->
  <uses-permission android:name="android.permission.RECORD_AUDIO" />
  <uses-permission android:name="android.permission.FOREGROUND_SERVICE_MICROPHONE" />

  <application>
    <service
      android:name="com.swmansion.audioapi.system.CentralizedForegroundService"
      android:foregroundServiceType="mediaPlayback|microphone"
      android:stopWithTask="true" />
  </application>
</manifest>
```

List only the `foregroundServiceType` values the app uses (`mediaPlayback`, `microphone`), each with its `FOREGROUND_SERVICE_*` permission. `android:stopWithTask="false"` keeps the service, and a recording in progress, alive after the user removes the app from the recents screen.

## Differences from React Native

- Audio files cannot be imported as assets: NitroUI's bundler loads images and fonts only. Decode from a URL or a file path.
- Notification artwork accepts a URL or a file path, not an image asset.
- Errors from system calls (permissions, session, devices) carry a message but no React Native error code.

## Development

This package lives in react-native-audio-api's repository. `shared/` and `android/src/main/java/com/swmansion/audioapi/system` are symlinks to react-native-audio-api's sources, created by `pnpm install` (`prepare` runs `scripts/shared-sources.js link`) and gitignored. `prepare` then runs `pnpm codegen` (the build type-checks against Nitrogen's output) and `pnpm build`, which writes the consumers' type declarations to `lib/typescript` (`tsconfig.build.json`; also gitignored), so apps type-check against `.d.ts` files rather than the shared sources. JS edits reach the dev server live, but the declarations change only on the next `pnpm build`, as with react-native-audio-api's `lib`. After changing a spec in `src/specs/`, run `pnpm codegen`.

To publish, run `pnpm pack:staged [output directory]` and publish the tarball it writes (`npm publish <tarball>`). It assembles the package in a temporary directory with the shared sources copied in (npm drops symlinks), checks the tarball contains them, and leaves the working tree untouched. A plain `pnpm pack` or `npm publish` in this directory is refused.

To use the package from a NitroUI app in this repository, declare it as `"nitro-audio-api": "workspace:*"` (see `apps/nitro-example`). pnpm links the package directory, and `nitro-ui prepare` runs Nitrogen at its real path and builds the native code from it; the dev server serves JS edits live. bun `file:` dependencies don't work: bun installs a copy of the directory. A tarball from `pnpm pack:staged` tests the published layout; it runs Nitrogen and `pnpm build` first and refuses to write a tarball without the shared sources or the declarations.

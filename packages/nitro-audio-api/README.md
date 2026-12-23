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
- NitroUI has no `Image.resolveAssetSource`. To use an imported image as notification artwork, save it once with `(await image.loadImage()).saveToTemporaryFileAsync('png')` and pass the path.
- NitroUI's app template shrinks resources in Android release builds. List drawables that only JavaScript names, such as a notification's artwork or icons, in a `tools:keep` file in `res/raw`.

## Development

This package is only NitroUI's side of the library: `src/registerModule.ts`, `cpp/`, `apple/` and `android/`. Everything else is react-native-audio-api's own source, reached through links in the gitignored `shared/`, so editing a file there edits the original. `pnpm install` creates the links, Nitrogen's bindings and the type declarations in `lib/`. Run `pnpm run prepare` again after adding a file next to a `react-native/` folder, changing a spec in `src/specs/` or changing the public types.

To release the package, run the `npm-audio-package-build.yml` workflow and pick `nitro-audio-api`. Keep its major and minor version the same as react-native-audio-api's. `pnpm create:package` writes the tarball that gets published, with real files in place of the links.

`apps/nitro-example` runs this package from the workspace.

For clangd, see `cpp/clangd/SETUP.md`.

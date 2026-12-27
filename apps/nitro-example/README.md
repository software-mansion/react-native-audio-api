# nitro-example

Three demos on [NitroUI](https://www.npmjs.com/package/nitro-ui-cli) and `nitro-audio-api`, picked on the home screen:

- **Nitro Elise**, a falling-tile rhythm game. Für Elise comes in three remixes, and the band grows with the player's combo. "Autoplay" under the songs plays every note perfectly, for recording video.
- **Snow Globe**, a 3D music box that plays when the phone is shaken. "Step inside" flies through the glass into the village: tap the church to ring its bell and bring the snow down from its roof, or the red door to walk into the house. iOS only.
- **Bell Storm**, a stress test: up to 2000 looping sources at once, and whether the audio thread keeps up.

## Running

NitroUI's CLI runs on Bun.

```sh
pnpm install                      # from the repository root
cd apps/nitro-example
pnpm start                        # dev server on :8081; then `i` builds iOS, `a` builds Android
```

Restart the dev server after deleting source files: it keeps the old module graph and fails to build. `--release` on `nitro-ui ios` / `nitro-ui android` makes an optimised build that needs no server.

After bumping the NitroUI packages, `pnpm exec nitro-ui upgrade --json` tells whether `ios/` and `android/` need changes.

## How it works

- **`src/App.tsx`** is a stack of the home screen, Nitro Elise's songs (`Menu.tsx`), its game, the snow globe and Bell Storm. The game's screen also shows the results. Leaving it unmounts the game, which stops the music. The focused screen decides which full-screen shader is attached: only one can be at a time.
- **`src/game/Band.ts`** plays the backing track on the audio clock. `sounds.ts` computes every instrument once as a short buffer, so a hit costs one buffer source. Each source's `onended` disconnects it and clears itself: a handler that stays set keeps the finished source in the audio graph, and after a few songs the audio thread starts to crackle.
- **`src/game/songs.ts`** holds the charts. A song is bars of eight steps (`'E5 D#5 . …'`) with a chord each; lanes follow the melody. A remix is a tempo, a drum groove and colours over the same bars.
- **`src/game/Match.ts`** judges taps and keeps score, without UI or audio.
- **`src/ui/motion.tsx`** runs animations on the platform (`view.animate`), including the falling tiles, which are placed by the audio clock when they appear and again after an interruption stops that clock. Taps are read per lane, because iOS hit-tests a moving view at its final position.
- **`Modules/ShaderBackdrop`** is an app-local Nitro module that draws the shader behind the app's root view: Metal on iOS, AGSL on Android 13+, a plain colour below. The two shader files hold the same image; change both.
- **`src/globe/Globe.tsx`** is the snow globe's screen, opened from the home screen on iOS only. Shaking the phone, or tapping the globe, whirls the snow up and winds the music box.
- **`src/globe/MusicBox.ts`** plays the tune, which slows down as the spring runs out and stops until the next shake.
- **`src/globe/village.ts`** places the church bell and the carollers around the listener, who moves with the camera. The places match `VillageShader.swift` (the church) and `SnowGlobeShader.swift` (the carollers), and the times of the flights and walks in `MusicBox.ts` match `SnowGlobeCamera.swift`: change both sides together.
- **`src/stress/Swarm.ts`** has no dropout counter to read, because the library doesn't offer one. It compares the audio clock with the wall clock: a clock that falls behind means missed audio.
- **`Modules/SnowGlobe`** draws the 3D globe with Metal and reads the motion sensors, which NitroUI has no API for. It is iOS only: on Android the module does nothing, and the home screen leaves the globe out. NitroUI's taps don't say where they were, so the module remembers the last touch and `touchedPart()` tells what was under it. The village and the room behind the red door are computed once, in the background at launch, into 3D textures of their shape and their light: detail there costs nothing per frame. `renderScale` in `SnowGlobeView.swift` is the knob when frames drop.

## NitroUI pitfalls

- The bundler can't import audio files.
- On iOS the stack's `replace` also closes the new screen (`nitro-ui-navigation` 0.6.1): only open screens and go back.
- On iOS, opening a screen while the last one is still closing logs `The action 'POP' … was not handled` in development (`nitro-ui-navigation` 0.6.1). The app carries on.
- Every navigation screen has a solid native background with no option to change it. `backdrop.attach()` clears it when a screen gets focus.
- Release builds run Android lint, which crashes on `nitro-audio-api`'s Kotlin because this repository symlinks it. `android/build.gradle.kts` turns `lintVital` off; apps that install the published package don't need that.

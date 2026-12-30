# nitro-example

Three demos on [NitroUI](https://www.npmjs.com/package/nitro-ui-cli) and `nitro-audio-api`:

- **Nitro Elise**: a falling-tile rhythm game. "Autoplay" plays every note perfectly, for recording video.
- **Snow Globe**: a 3D music box you shake and step into. Hold the glass and sing a note to give the carollers your voice, and tap "nitro-audio-api" for live numbers. "Auto tour" shows everything in 26 seconds, for recording video. iOS only.
- **Bell Storm**: a stress test with up to 2000 looping sources at once.

## Running

NitroUI's CLI runs on Bun.

```sh
pnpm install                      # from the repository root
cd apps/nitro-example
pnpm start                        # dev server on :8081; then `i` builds iOS, `a` builds Android
```

- Restart the dev server after deleting source files: it keeps the old module graph and fails to build.
- `--release` on `nitro-ui ios` / `nitro-ui android` makes an optimised build that needs no server. Measure Bell Storm only there: debug builds run most of the audio engine unoptimised.
- An old version on screen means the app remembers a dev server from another network. Pick the current one in its list of dev servers.
- After bumping the NitroUI packages, `pnpm exec nitro-ui upgrade --json` tells whether `ios/` and `android/` need changes.

## NitroUI pitfalls

- The bundler can't import audio files.
- iOS hit-tests a moving view at its final position, so the game reads taps per lane, not per tile.
- On iOS the stack's `replace` also closes the new screen (`nitro-ui-navigation` 0.6.1): only open screens and go back.
- On iOS, opening a screen while the last one is still closing logs `The action 'POP' … was not handled` in development (`nitro-ui-navigation` 0.6.1). The app carries on.

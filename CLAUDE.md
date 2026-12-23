# CLAUDE.md

`react-native-audio-api`: a Web Audio API-compatible audio engine for React Native (iOS, Android,
web), maintained by Software Mansion.

## Rules no check enforces

- The audio thread is real time: nothing it runs may allocate, lock, block or call into JS
  (`thread-safety-itc`). JS-side calls must never wait on it.
- Match the Web Audio spec (https://webaudio.github.io/web-audio-api/) for anything it defines;
  read it before implementing a node. RN-only additions must not change spec behaviour.
- Mirror the golden references (C++ under `packages/react-native-audio-api/common/cpp/audioapi/`,
  TS under `packages/react-native-audio-api/`): `core/effects/GainNode.h` (effect node),
  `core/sources/OscillatorNode.h` (scheduled source), `jsi/core/effects/GainNodeHostObject.h`
  (HostObject), `src/core/effects/GainNode.ts` (TS class). Explain any deviation.
- Android foreground service: its lifetime follows the notification's visibility, never recorder
  or player state. Keep new communication-session state in
  `system/session/CommunicationSession.kt`, not `AudioSession`.
- Comment only what the code can't say: why a choice was made, contracts, invariants, spec
  deviations. Never restate the code, narrate the change or refer to the conversation. Bad:
  `// Lock the mutex before reading`. Good: `// Leaf lock: never drop a recorder shared_ptr under
  it, or its destructor runs here.`

## Checks

`pnpm check` and `pnpm test` in each package you changed, whichever it defines. Agent docs are
linted by `scripts/check-agent-docs.mjs`: when a rule can be a type, lint or test, add that
instead of prose.

Add an entry to a skill or a CLAUDE.md only when the code or comment does not say it and it
cannot easily be deduced from the code: not what a doc comment, a type or the neighbouring code
already shows, but a decision, a trap the existing code leads into, or a failure seen at runtime.

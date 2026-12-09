# CLAUDE.md

`react-native-audio-api`: a Web Audio API-compatible audio engine for React Native (iOS, Android,
web), maintained by Software Mansion. pnpm monorepo: the library is `packages/react-native-audio-api`
(TS in `src/`, C++ engine in `common/cpp/audioapi/`, `android/`, `ios/`); demos live in
`apps/common-app`; public docs in `packages/audiodocs`, engine-internal docs in
`packages/internaldocs`.

## Rules no check enforces

- The audio thread is real time: nothing it runs may allocate, lock, block or call into JS
  (`thread-safety-itc`). JS-side calls must never wait on it.
- Match the Web Audio spec (https://webaudio.github.io/web-audio-api/) for anything it defines;
  read it before implementing a node. RN-only additions must not change spec behaviour.
- Mirror the golden references: `core/effects/GainNode.h` (effect node),
  `core/sources/OscillatorNode.h` (scheduled source), `HostObjects/effects/GainNodeHostObject.h`
  (HostObject), `src/core/GainNode.ts` (TS class). Explain any deviation.
- C++ consumers take interface types (`std::shared_ptr<I…>`, e.g. `IAudioEventHandlerRegistry`);
  concrete implementations are built only at platform bootstrap, so tests can substitute them.
- Android foreground service: its lifetime follows the notification's visibility, never recorder
  or player state. Keep new communication-session state in `system/CommunicationSession.kt`, not
  `MediaSessionManager`.
- Comment only what the code can't say: why a choice was made, contracts, invariants, spec
  deviations. Never restate the code, narrate the change or refer to the conversation. Bad:
  `// Lock the mutex before reading`. Good: `// Leaf lock: never drop a recorder shared_ptr under
  it, or its destructor runs here.`

## Checks

`pnpm check` and `pnpm test` in the package you changed, whichever it defines; `common-app` is
checked through `fabric-example`. Agent docs are linted by `scripts/check-agent-docs.mjs`: when a
rule can be a type, lint or test, add that instead of prose.

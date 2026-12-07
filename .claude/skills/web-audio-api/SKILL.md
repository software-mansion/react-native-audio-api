---
name: web-audio-api
description: >
  Web Audio API spec conformance and the browser passthrough layer (src/web-core/). Use when
  implementing a node that must match the spec, checking parameter defaults and ranges, changing
  src/web-core/ wrappers, deciding whether a feature is spec or an RN-only extension, or updating
  the coverage table. Trigger phrases: "web-core", "spec compliance", "coverage table",
  "api.web.ts", "Web Audio spec", "parameter default", "browser passthrough", "not in spec",
  "spec deviation", "webaudio.github.io".
---

# Web Audio API conformance

- The spec is the source of truth: https://webaudio.github.io/web-audio-api/ (render quantum,
  channel up/down-mixing, AudioParam automation, constructor defaults and error types). WPT in
  `packages/react-native-audio-api/wpt_tests` checks conformance (`pnpm wpt`).
- On web, `src/web-core/*.web.ts` wraps the browser's own nodes. The browser is authoritative:
  wrappers may add validation for error parity, never business logic.
- An RN-only feature that can work on web is implemented in web-core too; one that can be
  approximated gets a stub or polyfill.
- Mark coverage in `packages/audiodocs/docs/other/web-audio-api-coverage.mdx`.

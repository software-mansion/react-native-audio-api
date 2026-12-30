---
name: web-audio-api
description: >
  Web build of react-native-audio-api and Web Audio conformance bookkeeping: the src/web-core/
  browser passthrough wrappers, what RN-only features do on web, the WPT conformance suite and the
  public coverage table. Use when adding or changing a src/web-core/ wrapper or an api.web.ts
  export, deciding how an RN-only feature behaves on web, or updating the coverage table. Trigger
  phrases: "web-core", "api.web.ts", "browser passthrough", "coverage table".
---

# Web Audio API conformance

- WPT in `packages/react-native-audio-api/wpt_tests` checks conformance of the native engine
  (`pnpm wpt` in that package, through a Node binding of the built `lib/`) and, with
  `pnpm wpt:web`, of `src/web-core` in Chrome. CI compares both with the base branch.
- `src/web-core/*.web.ts` wraps the browser's own nodes. The browser is authoritative: wrappers
  may add validation for error parity with native, never business logic. `AudioBufferSourceNode` is
  the exception: it runs the C++ `BufferProcessor` as WebAssembly (`web/build.sh`, needs
  Emscripten), because a browser's own source cannot keep the pitch. `pnpm test:web` runs the
  native engine tests on it in Chrome; build `lib/` first.
- An RN-only feature that can work on web is implemented in web-core too. One that can be usefully
  approximated keeps the approximation, with its limits documented (`AudioDecodeStream.web.ts`
  slices a fully decoded buffer); only one that cannot gets a stub that throws (or rejects)
  `NotSupportedError` (`web-core/NotSupportedOnWeb.web.ts`), while a query with a truthful web
  answer (nothing is recording, no notification is shown) returns it.
- Mark coverage in `packages/audiodocs/docs/other/web-audio-api-coverage.mdx`.

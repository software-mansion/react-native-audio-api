# packages/audiodocs/

Docusaurus site for the public JS API. `docs/` is the `Next` version (tracks `main`);
`versioned_docs/version-latest/` is the `Latest` snapshot of `docs/`, re-cut at each release.

- Edit `docs/`. Edit the snapshot only when a fix must reach `Latest` readers before the next
  release, and make the same edit in `docs/` or the re-cut drops it. Don't "fix" absolute links in
  the snapshot; they are harmless there.
- In `docs/`, link with relative `.mdx` paths.
- Anchors come only from headings: a `<span id>` is not collected and the link fails the build.
  A badge in a heading leaks into its slug, so pin the anchor: `### \`name\` <Android /> {#name}`.
- `pnpm build` (broken links and anchors throw) runs only on publish, not in PR CI: run it locally
  after moving pages or headings.
- Fill `AudioNodePropsTable` with the Web Audio spec values for that node. `<ReadOnly />` means
  not reassignable (always on `AudioParam`s); `<Optional />` marks optional options.
- The site bundles the pinned npm release of `react-native-audio-api`, not the workspace source:
  web demos may only call APIs that release ships.
- The web `AnalyserNode` wrapper copies `fftSize` / `smoothingTimeConstant` into plain fields;
  assigning them does not reach the browser node, so demos rely on the defaults.
- `src/polyfills/audioListenerParams.ts` must stay until Firefox ships listener `AudioParam`s:
  without it every web `AudioContext` throws there.
- `docusaurus.config.js` disables `reexportExportsPresence` because the web entry re-exports the
  type-only `BaseAudioContext`.

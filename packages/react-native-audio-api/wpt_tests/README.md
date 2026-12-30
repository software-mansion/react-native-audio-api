# Node Bindings (JSI-only)

This directory contains the Node.js bootstrap for running Web Audio WPT against
`react-native-audio-api`.

## What this provides

- Native Node addon (`wpt_tests/src`) using JSI HostObjects via `node-api-jsi`.
- JSI-backed runtime installation (`jsi_install.cpp`).
- Smoke WPT harness (`wpt_tests/wpt/wpt-harness.mjs`) with allowlist + skip policy.
  Test files run in short-lived worker processes (`wpt-worker.mjs`, 25 files per
  worker by default): a native crash or hang costs one file instead of the run,
  and the parent process never loads the native module, so its exit is instant.
- Vendored Web Audio API tests under `wpt_tests/webaudio/` (~3 MB, full `webaudio` subtree).
- Manual conformance reporting (`wpt-results.mjs`) that produces a [wpt.fyi](https://wpt.fyi/results/webaudio/the-audio-api?label=experimental&label=master&aligned)-style markdown table.

## Prerequisites

- Node.js 22+
- CMake 3.14+
- Monorepo dependencies installed (`pnpm install` at repo root)

## Local workflow

From `packages/react-native-audio-api`:

1. Build JS + native addon:
   - `pnpm wpt:build`
2. List selected smoke tests:
   - `pnpm wpt:list`
3. Run smoke WPT:
   - `pnpm wpt`
4. Run filtered subset:
   - `node ./wpt_tests/wpt/wpt-harness.mjs --filter gain`

### Engine tests

`wpt_tests/engine/*.test.mjs` render audio through the TypeScript API and the native addon and check the
samples, for behaviour that WPT does not cover: a source with pitch correction must have no latency
and no clicks. After `pnpm wpt:build`, run them with `pnpm test:engine`.

### Web build

`pnpm wpt:web` runs the same files against the web build (`lib/module`) in Chrome, with the classes of
the library in the place of the browser's. It needs `pnpm build` before, but not the native addon.
`--filter`, `--report-json` and `--allow-failures` work as for the native run. Chrome is looked up in its
usual place; set `CHROME` to use another one.

`pnpm test:web` runs the engine tests and those in `wpt_tests/web/*.test.mjs` the same way.

### Testing the JS layer of a published npm version

Set `RN_AUDIO_API_APP_ROOT` to an app directory to load the `react-native-audio-api` JS wrappers the way a `require()` from that app would resolve them (its `node_modules`, or a hoisted ancestor copy in a monorepo) instead of the workspace `lib/commonjs`:

```bash
RN_AUDIO_API_APP_ROOT=/path/to/app pnpm wpt:only
```

Classes missing from an older version are skipped with a warning, so tests using them fail at runtime rather than crashing the harness. The native addon is not affected — it is always built from the workspace C++ sources.

## Maintainer conformance report

Full WPT runs are intentionally manual for docs refresh. CI runs the smoke profile
twice on every PR (base branch vs head), compares per-category pass counts, and
fails only when any category or the overall summary regresses relative to base.

A full smoke run completes in well under 5 minutes and is deterministic: the same
run always produces identical, complete numbers.

1. Build once:
   - `pnpm wpt:build`
2. Run the report profile and write artifacts:
   - `pnpm wpt:report`
   - writes `wpt_tests/results/latest.json`
   - writes `wpt_tests/results/latest.md`
3. Update the docs summary in one step:
   - `pnpm wpt:report:docs`
   - runs the suite twice — once against the workspace build (`main`) and once
     against the stable release installed in `apps/common-app`
     (`pnpm wpt:report:stable`, writes `wpt_tests/results/stable.json`)
   - regenerates the WPT summary block in
     `packages/audiodocs/docs/other/web-audio-api-coverage.mdx` as a
     side-by-side latest-release vs `main` table
4. Review and commit the docs change. Raw result files stay local by default.

CI helpers:

- `pnpm wpt:web --allow-failures --report-json <path>`: the web report; CI compares it with the base
  branch like the native one
- `pnpm wpt:ci-report`: build + smoke run with `--allow-failures` (always writes JSON)
- `pnpm wpt:compare --baseline <base.json> --candidate <head.json>`: non-regression gate.
  When both reports carry per-file data (`files` array, including failing subtest
  names), the gate is exact: it also fails on new failing subtests hidden behind
  unchanged pass counts, and on files that crashed, hung, or disappeared. Older
  reports without `files` fall back to the category-count comparison.

Useful flags:

- `--profile smoke` (default): `the-audio-api` subtree, aligned with wpt.fyi
- `--profile full`: entire vendored `webaudio/` tree
- `--report-json <path>` / `--write-markdown <path>`: custom output locations
- `--allow-failures`: exit 0 after a completed run even when assertions fail
- `--batch-size <n>`: files per worker process (default 25); `0` disables
  isolation and runs everything in one process
- `--inactivity-timeout <seconds>`: kill a worker that emits no events for this
  long, record the stuck file as `timeout`, and resume after it (default 120)
- `--update-docs`: rewrite the summary block in the audiodocs coverage page
- `pnpm wpt:markdown`: regenerate markdown from an existing JSON report

The published conformance summary lives in the docs, not here:
`packages/audiodocs/docs/other/web-audio-api-coverage.mdx`.

## Troubleshooting

- **Native addon fails to load**
  - Rebuild with `pnpm node:build`.
- **Device-related instability in CI**
  - Node test backend is sink-less; keep tests within the smoke profile.
- **Runner appears hung**
  - The inactivity watchdog kills a silent worker after `--inactivity-timeout`
    and resumes past the stuck file, so a hang costs one file, not the run.
  - A worker whose native teardown hangs after finishing its batch is killed
    after a grace period — the log line "native teardown hung; killed" is
    informational, not a test failure.
  - Kill stale processes: `pkill -f wpt-harness.mjs; pkill -f wpt-worker.mjs`
  - Some tests are excluded in `wpt/skip-list.json` (crashtests, AudioWorklet, known engine hangs).
- **Subset runs**
  - `pnpm wpt --filter gain` or `node ./wpt_tests/wpt/wpt-harness.mjs --filter the-analysernode-interface`

## Scope

The Node harness exports only spec Web Audio API classes via `wpt-api.js` (no recorder, decoder, or worklet nodes). Failures for unimplemented spec APIs (e.g. `PannerNode`, `DynamicsCompressorNode`) are expected until those nodes land.

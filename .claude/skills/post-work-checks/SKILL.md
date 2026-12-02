---
name: post-work-checks
description: >
  Ordered quality gate checklist to run after every code change in react-native-audio-api.
  Covers formatting, linting, type checking, C++ tests, JS tests, enum sync validation,
  and tiered local validation (validate.sh) for native builds CI does not run.
  Documents what lefthook pre-commit hooks run automatically vs what must be run manually.
  Use at the end of any implementation task before opening a PR.
  Trigger phrases: "post-work", "before PR", "before commit", "check quality", "run linter",
  "run tests", "format code", "lefthook", "pre-commit", "pnpm test", "pnpm lint",
  "validate", "validate:fast", "validate:full".
---

# Skill: Post-Work Checks

Run these checks after any code change and before opening a PR.

---

## Quick Reference — Local Validation Tiers

CI runs each changed package's `check` and `test` scripts (`ci.yml`). The library's `test` runs Jest and only the C++ suites whose paths your changes touch (`run-tests.sh affected`: smoke for `common/cpp/`, graph for graph code); outside pull requests it runs all of them. CI also builds the example app for Android and iOS when native code changes (`native-build.yml`). Use `validate.sh` locally for the same checks before pushing:

```bash
pnpm validate:fast          # CI parity — always run before opening a PR
pnpm validate:cpp           # C++ smoke
pnpm validate:cpp-extended  # C++ extended (all categories)
pnpm validate:android       # Android native build (requires ANDROID_HOME)
pnpm validate:ios           # iOS native build (macOS only)
pnpm validate:full          # --fast with every C++ suite + --android + --ios
```

Equivalent: `./scripts/validate.sh --fast` (etc.)

### Which tier to run

| Changed paths                               | Minimum validation               |
| ------------------------------------------- | -------------------------------- |
| `src/`, types only                          | `--fast`                         |
| `common/cpp/core/`, `dsp/`, `utils/`        | `--fast`                         |
| `common/cpp/HostObjects/`                   | `--fast` + `--android` + `--ios` |
| `android/src/main/cpp/` or `java/`          | `--fast` + `--android`           |
| `ios/audioapi/`                             | `--fast` + `--ios`               |
| `CMakeLists.txt`, `build.gradle`, `podspec` | `--full`                         |

The C++ test binary does not compile the node HostObjects (`AudioNodeHostObject.cpp` and its subclasses), so `--fast` says nothing about them. The quickest local build that does is the WPT addon: `pnpm --filter react-native-audio-api node:build`, then `wpt:filter <pattern>` to exercise them through the TS layer.

Graph changes under `common/cpp/audioapi/core/utils/graph/` → also run `pnpm validate:cpp-extended` or `pnpm --filter react-native-audio-api test:cpp:extended -- graph`.

---

## Quick Reference — Individual Commands

```bash
pnpm check                   # build every package, then its `check`, as CI runs it
pnpm test                    # every package's `test` (library: Jest + affected C++ suites)
pnpm format                  # auto-fix all formatting
pnpm lint                    # lint all workspaces
pnpm typecheck               # TypeScript type checking
pnpm --filter react-native-audio-api check:enums   # only if a mirrored enum touched
pnpm --filter react-native-audio-api check:host-independence   # React Native kept in its adapters
pnpm --filter react-native-audio-api check:oldarch-spec        # TS spec mirrored in the old-arch Java spec
```

---

## What lefthook Runs Automatically

Hooks run when lefthook is installed (`lefthook install`).

### Pre-commit (every `git commit`)

| Hook           | Command                                                                        |
| -------------- | ------------------------------------------------------------------------------ |
| Format check   | `pnpm format:check` (JS/TS via oxfmt, C++ via clang-format, Kotlin via ktlint) |
| Lint           | `pnpm lint` (JS/TS via oxlint with type-aware rules, C++, Kotlin)              |
| Type check     | `pnpm typecheck` (only when staged files match `*.{js,ts,jsx,tsx}`)            |
| Commit message | `commitlint`                                                                   |

**If a hook fails, the commit is aborted.** Fix the issue and re-commit — do NOT use `--no-verify`.

`pnpm lint` runs oxlint from each package directory with that package's own `.oxlintrc.json` (`apps/common-app` has one), while editors apply the stricter root `.oxlintrc.json` (`tsdoc/syntax`, `import/consistent-type-specifier-style` as errors). To see what the editor reports, run `pnpm exec oxlint -c .oxlintrc.json <path>` from the root. oxfmt's `jsdoc: true` rewraps comments to 80 columns and can split a code span across lines (`tsdoc-code-span-missing-delimiter`); reword so the span doesn't land on a line break, then re-run oxfmt and check. Vendored files need an ignore in both the root and the package config.

There is no pre-push hook — `pnpm validate:fast` (and native/C++ extended tiers) are run manually before opening a PR. Native builds (`validate:android`, `validate:ios`, `validate:full`) and extended C++ (`validate:cpp-extended`) are never run by lefthook.

---

## What Must Be Run Manually

These are not covered by lefthook:

### CI-parity gate (before opening a PR)

```bash
pnpm validate:fast
```

### Native compile checks (when platform code changes)

```bash
pnpm validate:android   # pnpm --filter … build:android (~3–4 min)
pnpm validate:ios       # pnpm --filter … build:ios (macOS only)
pnpm validate:full      # --fast with every C++ suite + --android + --ios
```

Autolinking registers workspace packages under their real `packages/` path (`apps/common-app/scripts/dependencies.js` follows the `node_modules` symlink), so Gradle and CocoaPods build local edits in `packages/react-native-audio-api/` directly.

### Extended graph (when graph / audio-thread code changes)

```bash
pnpm validate:cpp-extended       # all extended categories
# or: pnpm --filter react-native-audio-api test:cpp:extended -- graph
```

### C++ tests only

```bash
pnpm validate:cpp                                            # smoke via validate.sh
pnpm --filter react-native-audio-api test:cpp           # smoke
pnpm --filter react-native-audio-api test:cpp:full      # smoke + all extended
```

**When**: after any change to `common/cpp/audioapi/core/`, `dsp/`, or `utils/` C++ files. Prefer smoke for a fast C++-only loop; see `common/cpp/test/TESTING.md`. Run `pnpm validate:fast` before opening a PR.

### Library unit tests (JS + C++)

```bash
pnpm test   # from monorepo root — runs test:js + test:cpp
```

**When**: after any change to C++ files or TypeScript files in `src/`. Prefer this for a quick local test loop covering both TS and C++ logic; run `pnpm validate:fast` before opening a PR.

### Native enum sync check

```bash
pnpm --filter react-native-audio-api check:enums
```

Runs `packages/react-native-audio-api/scripts/check-enum-sync.sh`, which compares every
enum mirrored from C++: into Kotlin (`AudioEvent`, `RecorderState`, crossing JNI) and into
TypeScript (`FileFormat`, `FileDirectory`, `BitDepth`, `IOSAudioQuality` from
`AudioFileProperties.h`, crossing JSI). Both cross as plain ints, so entry _order_ and
values are the contract: an entry without an initializer counts as previous + 1, which is
also how a Kotlin ordinal counts. Names are compared ignoring case and underscores, since
the languages name entries differently by convention. An enum the script finds no entries
for fails the check. Add a new pair to the `MIRRORED_ENUMS` table at the top of the script.

**When**: only when you modify one of those enums or any file that maps event names across
C++/Kotlin/TypeScript. Skip this step if you already ran `validate:fast` (it includes enum sync).

### Host-independence and old-architecture spec checks

```bash
pnpm --filter react-native-audio-api check:host-independence
pnpm --filter react-native-audio-api check:oldarch-spec
```

`scripts/check-host-independence.js` keeps React Native inside its adapters, because the React
Native build compiles a stray dependency fine and only another host (nitro-ui) breaks:

- React headers in common C++ outside `common/cpp/audioapi/react/`.
- React in iOS code outside `AudioAPIModule.{h,mm}`.
- React in Android C++ outside `android/AudioAPIModule.{h,cpp}`.
- `com.facebook.*` (other than fbjni and ProGuard) in Kotlin under `system/`.
- `react-native` imports or Metro's `__DEV__` in any TS file reachable from `src/core-api.ts`
  (platform variants included, `.web` excluded).

`scripts/check-oldarch-spec.js` compares `src/specs/NativeAudioAPIModule.ts` with the
hand-maintained `android/src/oldarch/NativeAudioAPIModuleSpec.java`: same methods, same order,
same kind (a TS method returning a non-Promise value is `isBlockingSynchronousMethod`). Gradle only
compiles that file with `newArchEnabled=false`, so drift breaks old-architecture apps silently.
It does not compare parameter types.

**When**: both run in `check` (CI, `validate:fast`). Run them directly after moving code between
an adapter and shared code, or after changing the TurboModule spec.

---

## Per-Language Commands

These scripts live on the `react-native-audio-api` workspace. From the monorepo root:

```bash
# TypeScript/JavaScript
pnpm --filter react-native-audio-api lint:js
pnpm --filter react-native-audio-api format:js

# Shared C++
pnpm --filter react-native-audio-api format:common
pnpm --filter react-native-audio-api lint:cpp

# Android
pnpm --filter react-native-audio-api format:android:cpp
pnpm --filter react-native-audio-api format:android:kotlin
pnpm --filter react-native-audio-api lint:kotlin

# iOS
pnpm --filter react-native-audio-api format:ios
pnpm --filter react-native-audio-api lint:ios
```

---

## Recommended Order

Later steps may surface issues caused by earlier ones — run in this order:

1. `pnpm format` — fix formatting first (removes noise from lint)
2. `pnpm lint` — catch remaining code issues
3. `pnpm typecheck` — catch TypeScript errors
4. `pnpm validate:fast` — full CI-parity gate (or `pnpm test` / `test:cpp` for a quick local loop; always run `--fast` before opening a PR)
5. `pnpm validate:cpp-extended` — when graph / audio-thread code changed
6. `pnpm validate:android` / `pnpm validate:ios` / `pnpm validate:full` — when native code or build files changed (see decision table above)

---

_Maintenance: see [maintenance.md](maintenance.md)._

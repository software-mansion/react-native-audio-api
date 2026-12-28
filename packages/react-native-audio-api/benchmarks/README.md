# Benchmarks

Renders the same Web Audio graphs offline in our engine and in browsers, and times the rendering.

From `packages/react-native-audio-api`:

```bash
pnpm bench                       # builds the Node addon, then runs everything
pnpm bench:only --filter glide   # skips the build, runs what matches
pnpm bench:only --chromium       # also runs them in Chrome, for its times and loudness
```

To compare two branches, run `pnpm bench` on each. CI does the comparison on pull requests that change
the engine, with `--baseline <package directory>`, and posts one table for both platforms. There,
🔴 marks a time more than 10% slower than the base branch and 🟢 one more than 10% faster.
The Chromium column has one time per platform, measured on the same runner as ours. Its marks also rate
our time: 🟢 means that we are more than 10% faster than Chromium on that platform, 🔴 more than 10%
slower.

`--chromium` runs the same graphs in your installed Chrome (or the one at `CHROME_PATH`). A 🔴 next
to the loudness means the two engines produced audio of different loudness, so their times may not be
comparable.

For another browser, open `index.html` in it and press Run. Keep the tab in front: browsers slow down
background tabs.

Only compare numbers from the same machine. The addon uses the vector code of the platform it stands
in for: Accelerate on a Mac, as on iOS, and NEON on ARM Linux, as on Android.

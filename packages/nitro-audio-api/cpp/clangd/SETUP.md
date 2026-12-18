`generate-and-copy.sh` adds this package's C++ and Objective-C++ files to the `compile_commands.json` in the repo root, for clangd (VS Code, Cursor, etc.).

**Generate compile_commands.json**

From the repo root:

```bash
pnpm setup:clangd
```

Runs react-native-audio-api's setup, which covers the shared sources, and then this one. Run it again after adding a C++ file here or updating NitroUI.

**Prerequisites**

- An Android build of `apps/nitro-example`, which has the flags and NitroUI's include paths. `pnpm setup:clangd:clean` doesn't make one.
- **iOS files**: macOS with Xcode. The script writes their flags itself, because Xcode doesn't export them.

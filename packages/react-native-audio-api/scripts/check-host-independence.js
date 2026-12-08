#!/usr/bin/env node
// Verifies that code shared by every host (React Native, nitro-ui, ...) does not depend on React
// Native. React Native code lives in folders named `react-native/` and nowhere else:
//
//   - C++ and Objective-C++: only files in a `react-native/` folder use React headers or types.
//   - TypeScript: nothing reachable from `src/core-api.ts` or `src/hooks` is in `src/react-native/`,
//     imports `react-native` or reads Metro's `__DEV__`.
//   - Kotlin has no such folder, as autolinking expects `AudioAPIPackage` in the root package:
//     nothing under `com.swmansion.audioapi.system` imports `com.facebook.*` beyond fbjni and
//     ProGuard annotations, nor the root package (nitro-audio-api compiles system/ alone).
//   - TypeScript: no top-level declaration reachable from those entries is named like a JSI
//     global (`src/module/globals.d.ts`). A bundler that scope-hoists modules into one
//     script (NitroUI's) turns it into a global that replaces the native one.
//
// The compilers cannot catch this: React Native is on every include path and in every
// dependency graph of the React Native build, so a stray include builds fine there and only
// breaks another host.

const fs = require('fs');
const path = require('path');

const packageDir = path.resolve(__dirname, '..');
const violations = [];

function filesUnder(dir, extensions) {
  const absolute = path.join(packageDir, dir);
  if (!fs.existsSync(absolute)) {
    return [];
  }
  return fs
    .readdirSync(absolute, { recursive: true })
    .filter((file) => extensions.some((extension) => file.endsWith(extension)))
    .map((file) => path.join(dir, file));
}

function checkLines(files, isForbidden, isAllowedFile, rule) {
  for (const file of files) {
    if (isAllowedFile(file)) {
      continue;
    }
    const lines = fs.readFileSync(path.join(packageDir, file), 'utf8').split('\n');
    lines.forEach((line, index) => {
      if (isForbidden(line)) {
        violations.push(`${file}:${index + 1}: ${rule}\n    ${line.trim()}`);
      }
    });
  }
}

const reactInclude = /^\s*#\s*(include|import)\s*[<"](ReactCommon|React|react|cxxreact|jsireact)\//;
const cppSources = ['.h', '.hpp', '.cpp', '.mm', '.m'];

checkLines(
  ['common/cpp/audioapi', 'ios/audioapi', 'android/src/main/cpp'].flatMap((dir) =>
    filesUnder(dir, cppSources)
  ),
  (line) => reactInclude.test(line) || /\bRCT[A-Z]\w*/.test(line) || /facebook::react\b/.test(line),
  (file) => file.split(path.sep).includes('react-native'),
  'React in shared native code (only a react-native/ folder may use it)'
);

checkLines(
  filesUnder('android/src/main/java/com/swmansion/audioapi/system', ['.kt', '.java']),
  (line) => /^\s*import\s+com\.facebook\.(?!jni\.|proguard\.)/.test(line),
  () => false,
  'React Native (or its Fresco) in Kotlin under system/ (move it to the root package)'
);

// nitro-audio-api compiles system/ through a symlink, without the root package (the RN adapter).
checkLines(
  filesUnder('android/src/main/java/com/swmansion/audioapi/system', ['.kt', '.java']),
  (line) => /^\s*import\s+com\.swmansion\.audioapi\.(?!system\.)/.test(line),
  () => false,
  'Kotlin under system/ importing the React Native adapter package (other hosts compile system/ alone)'
);

// TypeScript: walk the import graph from the host-independent entry, resolving each relative
// import the way Metro does for a native build (platform variants included, `.web` excluded).
const tsCandidates = ['.native.ts', '.ios.ts', '.android.ts', '.ts', '.tsx'];

function resolveImport(fromFile, specifier) {
  const base = path.resolve(path.dirname(fromFile), specifier);
  const resolved = [];
  for (const stem of [base, path.join(base, 'index')]) {
    for (const extension of tsCandidates) {
      if (fs.existsSync(stem + extension)) {
        resolved.push(stem + extension);
      }
    }
    if (resolved.length > 0) {
      return resolved;
    }
  }
  return resolved;
}

const jsiGlobals = new Set(
  [
    ...fs
      .readFileSync(path.join(packageDir, 'src/module/globals.d.ts'), 'utf8')
      .matchAll(/^\s*var (\w+)\s*:/gm),
  ].map((match) => match[1])
);
const topLevelDeclaration =
  /^(?:export\s+)?(?:default\s+)?(?:abstract\s+)?(?:class|function\*?|const|let|var|enum)\s+(\w+)/;

const importPattern = /(?:import|export)\s[^'"]*?from\s+['"]([^'"]+)['"]|import\s*\(?\s*['"]([^'"]+)['"]|require\(\s*['"]([^'"]+)['"]\s*\)/g;
const visited = new Set();
// The shared core, and the React hooks that NitroUI's package exports next to it.
const entries = ['src/core-api.ts', 'src/hooks/index.ts'];
const pending = entries.map((entry) => path.join(packageDir, entry));

while (pending.length > 0) {
  const file = pending.pop();
  if (visited.has(file)) {
    continue;
  }
  visited.add(file);

  const source = fs.readFileSync(file, 'utf8');
  const relativeFile = path.relative(packageDir, file);
  if (relativeFile.startsWith(path.join('src', 'react-native') + path.sep)) {
    violations.push(`${relativeFile}: reachable from src/core-api.ts`);
  }
  for (const match of source.matchAll(importPattern)) {
    const specifier = match[1] ?? match[2] ?? match[3];
    if (specifier.startsWith('.')) {
      pending.push(...resolveImport(file, specifier));
    } else if (specifier === 'react-native' || specifier.startsWith('react-native/')) {
      const line = source.slice(0, match.index).split('\n').length;
      violations.push(
        `${relativeFile}:${line}: imports '${specifier}', reachable from ${entries.join(' or ')}\n    ${match[0]}`
      );
    }
  }
  source.split('\n').forEach((line, index) => {
    const declared = line.match(topLevelDeclaration)?.[1];
    if (declared !== undefined && jsiGlobals.has(declared)) {
      violations.push(
        `${relativeFile}:${index + 1}: top-level '${declared}' shares its name with a JSI global, which a scope-hoisting bundler replaces\n    ${line.trim()}`
      );
    }
    if (/\b__DEV__\b/.test(line) && !/^\s*(\/\/|\*)/.test(line)) {
      violations.push(
        `${relativeFile}:${index + 1}: reads Metro's __DEV__, reachable from ${entries.join(' or ')}\n    ${line.trim()}`
      );
    }
  });
}

if (violations.length > 0) {
  console.error(`❌ Shared code is not host-independent (${violations.length}):\n`);
  console.error(violations.join('\n'));
  console.error(
    '\nKeep React Native in its adapters (see the turbo-modules skill, "Host-independent bootstrap").'
  );
  process.exit(1);
}

console.log(
  `✅ Shared code is host-independent (${visited.size} TS files reachable from ${entries.join(' and ')}).`
);

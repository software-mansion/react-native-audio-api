#!/usr/bin/env node
// Places react-native-audio-api's host-independent sources inside this package, where SwiftPM,
// Gradle and the bundler can reach them (SwiftPM rejects sources outside a package's root).
//
//   link  symlinks to the sibling package; the repository keeps these, so edits are shared.
//   copy  real copies, for `npm pack` (which drops symlinks); `postpack` links them again.
//
// `shared/` mirrors react-native-audio-api's own layout, so its prebuilt-binaries script finds
// its destinations (`common/cpp/audioapi/external`, `android/src/main/jniLibs`) unchanged.

import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const packageDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const sourcePackageDir = path.resolve(packageDir, '../react-native-audio-api');

// [path in this package, path in react-native-audio-api]
const entries = [
  ['shared/common/cpp', 'common/cpp'],
  ['shared/ios', 'ios'],
  ['shared/android/src/main/cpp', 'android/src/main/cpp'],
  ['shared/android/src/main/res', 'android/src/main/res'],
  ['shared/scripts/download-prebuilt-binaries.sh', 'scripts/download-prebuilt-binaries.sh'],
  ['shared/src', 'src'],
  [
    'android/src/main/java/com/swmansion/audioapi/system',
    'android/src/main/java/com/swmansion/audioapi/system',
  ],
];

// Downloaded binaries, build output and tests: never part of the package.
const excluded = [
  'common/cpp/audioapi/external/android',
  'common/cpp/audioapi/external/include_ffmpeg',
  'common/cpp/audioapi/external/xcframeworks',
  'common/cpp/audioapi/external/ffmpeg_ios',
  'common/cpp/audioapi/external/iphoneos',
  'common/cpp/audioapi/external/iphonesimulator',
  'common/cpp/audioapi/external/macosx',
  'common/cpp/test',
  'ios/build',
].map((relative) => path.join(sourcePackageDir, relative));

function isExcluded(source) {
  const name = path.basename(source);
  return (
    name.startsWith('.') ||
    name === '__tests__' ||
    excluded.some((root) => source === root || source.startsWith(root + path.sep))
  );
}

function remove(target) {
  fs.rmSync(target, { recursive: true, force: true });
}

function link(target, source) {
  remove(target);
  fs.mkdirSync(path.dirname(target), { recursive: true });
  fs.symlinkSync(path.relative(path.dirname(target), source), target);
}

function copy(target, source) {
  remove(target);
  fs.cpSync(source, target, {
    recursive: true,
    filter: (from) => !isExcluded(from),
  });
}

const mode = process.argv[2];
if (mode !== 'link' && mode !== 'copy') {
  console.error('Usage: shared-sources.js <link|copy>');
  process.exit(1);
}

for (const [target, source] of entries) {
  (mode === 'link' ? link : copy)(path.join(packageDir, target), path.join(sourcePackageDir, source));
}
console.log(`Shared sources ${mode === 'link' ? 'linked' : 'copied'} into ${path.relative(process.cwd(), packageDir) || '.'}.`);

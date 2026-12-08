#!/usr/bin/env node
// Places react-native-audio-api's host-independent sources inside this package, where SwiftPM,
// Gradle and the bundler can reach them (SwiftPM rejects sources outside a package's root).
//
//   link          symlinks in this package to the sibling package, so edits are shared. Run by
//                 `prepare` on install; the links are gitignored, never committed.
//   copy <root>   real copies under another package root, for `scripts/pack.js` (npm drops
//                 symlinks from tarballs). This package's own links are left alone.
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
  'common/cpp/clangd',
  'common/cpp/cursor',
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

export const sharedEntries = entries.map(([target]) => target);

/** Links the shared sources into this package. */
export function linkShared() {
  for (const [target, source] of entries) {
    link(path.join(packageDir, target), path.join(sourcePackageDir, source));
  }
}

/** Copies the shared sources under `root`, laid out as in this package. */
export function copyShared(root) {
  for (const [target, source] of entries) {
    copy(path.join(root, target), path.join(sourcePackageDir, source));
  }
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const [mode, root] = process.argv.slice(2);
  if (mode === 'link') {
    linkShared();
    console.log('Linked the shared sources from react-native-audio-api.');
  } else if (mode === 'copy' && root) {
    copyShared(path.resolve(root));
    console.log(`Copied the shared sources into ${root}.`);
  } else {
    console.error('Usage: shared-sources.js link | shared-sources.js copy <root>');
    process.exit(1);
  }
}

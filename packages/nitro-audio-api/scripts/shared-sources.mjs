#!/usr/bin/env node
// Fills `shared/` with react-native-audio-api's sources, laid out as in that package and without
// its React Native code: SwiftPM, CMake and the bundler only accept files under this package.
//
//   link   symlinks, so an edit is an edit of the shared file. `prepare` runs it on install.
//   copy   real files, for the tarball: npm leaves symlinks out. `prepare` runs it while packing.

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const packageDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const sourceDir = path.resolve(packageDir, '../react-native-audio-api');
const sharedDir = path.join(packageDir, 'shared');

const entries = [
  'common/cpp/audioapi',
  'ios/audioapi',
  'ios/spm',
  'android/audioapi.gradle',
  'android/proguard-rules.pro',
  'android/src/main/cpp/audioapi',
  'android/src/main/java/com/swmansion/audioapi/system',
  'android/src/main/res',
  'scripts/download-prebuilt-binaries.sh',
  'src',
];

// Every `react-native` folder, and the entries of the React Native and web builds.
const hostOnly = /(^|\/)react-native(\/|$)|^src\/(index\.ts|api\.web\.ts|web-core|plugin|mock|development)(\/|$)/;

const targetOf = (entry) => {
  const target = path.join(sharedDir, entry);
  fs.mkdirSync(path.dirname(target), { recursive: true });
  return target;
};

/** Links a folder whole unless something inside it has to stay out. */
function link(entry) {
  const source = path.join(sourceDir, entry);
  if (hostOnly.test(entry)) {
    return;
  }
  if (
    fs.statSync(source).isDirectory() &&
    fs.readdirSync(source, { recursive: true }).some((child) => hostOnly.test(`${entry}/${child}`))
  ) {
    fs.readdirSync(source).forEach((child) => link(`${entry}/${child}`));
    return;
  }
  const target = targetOf(entry);
  fs.symlinkSync(path.relative(path.dirname(target), source), target);
}

/** Copies the files git knows or would add, so downloaded binaries and leftovers stay out. */
function copy() {
  execFileSync('git', ['ls-files', '-z', '--cached', '--others', '--exclude-standard', ...entries], {
    cwd: sourceDir,
    encoding: 'utf8',
    maxBuffer: Infinity,
  })
    .split('\0')
    .filter((file) => file && !hostOnly.test(file) && !/\/__tests__\/|\.web\.tsx?$/.test(file))
    .forEach((file) => fs.copyFileSync(path.join(sourceDir, file), targetOf(file)));
}

const mode = process.argv[2];
if (mode !== 'link' && mode !== 'copy') {
  console.error('Usage: shared-sources.mjs link|copy');
  process.exit(1);
}

fs.rmSync(sharedDir, { recursive: true, force: true });
if (mode === 'link') {
  entries.forEach(link);
} else {
  copy();
}

#!/usr/bin/env node
// Builds the publishable tarball: `node scripts/pack.js [output directory]`, then publish that
// tarball (`npm publish <tarball>`).
//
// npm drops symlinks from tarballs, and this package links react-native-audio-api's sources into
// `shared/`. So the package is assembled in a temporary staging directory, with the shared
// sources copied in, and packed from there: the working tree is never rewritten. A plain
// `npm pack` or `npm publish` here is refused (`prepack`, `prepublishOnly`).

import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

import { copyShared } from './shared-sources.js';

const packageDir = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const outputDir = path.resolve(process.argv[2] ?? packageDir);

// This package's own files; `shared/` and the Kotlin `system` sources come from copyShared.
const ownEntries = [
  'README.md',
  'package.json',
  'Package.swift',
  'nitro.json',
  'src',
  'cpp',
  'apple',
  'android/nitro-ui.gradle',
  'android/nitro-ui.cmake',
  'android/proguard-rules.pro',
  'android/src',
  'nitrogen/generated',
  'lib',
];

// One file per kind of content a broken pack would lose.
const requiredFiles = [
  'LICENSE',
  'shared/common/cpp/audioapi/AudioAPIModuleInstaller.h',
  'shared/ios/audioapi/ios/AudioAPIHost.mm',
  'shared/android/src/main/cpp/audioapi/android/AudioAPIHost.cpp',
  'shared/android/src/main/res/drawable/skip_forward_15.xml',
  'shared/scripts/download-prebuilt-binaries.sh',
  'shared/src/core-api.ts',
  'android/src/main/java/com/swmansion/audioapi/system/MediaSessionManager.kt',
  'nitrogen/generated/shared/javascript/AudioSystem.cjs',
  'Package.swift',
  'lib/typescript/src/index.d.ts',
  'lib/typescript/shared/src/hooks/useAudioInput.d.ts',
];

execFileSync(path.join(packageDir, 'node_modules/.bin/nitrogen'), {
  cwd: packageDir,
  stdio: ['ignore', 'ignore', 'inherit'],
});
// The consumers' type declarations (`lib/typescript`), from the current shared sources.
execFileSync('pnpm', ['build'], { cwd: packageDir, stdio: ['ignore', 'ignore', 'inherit'] });

const stage = fs.mkdtempSync(path.join(os.tmpdir(), 'nitro-audio-api-'));
try {
  for (const entry of ownEntries) {
    fs.cpSync(path.join(packageDir, entry), path.join(stage, entry), {
      recursive: true,
      // The shared links (e.g. the Kotlin `system` link under android/src) come from copyShared.
      filter: (from) => !fs.lstatSync(from).isSymbolicLink(),
    });
  }
  copyShared(stage);
  fs.copyFileSync(path.resolve(packageDir, '../../LICENSE'), path.join(stage, 'LICENSE'));

  // The published manifest carries no scripts: they only work inside the repository.
  const manifestPath = path.join(stage, 'package.json');
  const manifest = JSON.parse(fs.readFileSync(manifestPath, 'utf8'));
  delete manifest.scripts;
  delete manifest.devDependencies;
  fs.writeFileSync(manifestPath, `${JSON.stringify(manifest, null, 2)}\n`);

  fs.mkdirSync(outputDir, { recursive: true });
  const [result] = JSON.parse(
    execFileSync('npm', ['pack', '--json', '--pack-destination', outputDir], {
      cwd: stage,
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'inherit'],
    })
  );
  const tarball = path.join(outputDir, result.filename);
  const packed = new Set(result.files.map((file) => file.path));
  const missing = requiredFiles.filter((file) => !packed.has(file));
  if (missing.length > 0) {
    fs.rmSync(tarball, { force: true });
    console.error(`❌ The tarball lacks ${missing.join(', ')}; nothing was written.`);
    process.exit(1);
  }
  console.log(
    `✅ ${tarball}: ${result.entryCount} files, ${(result.size / 1e6).toFixed(1)} MB.`
  );
} finally {
  fs.rmSync(stage, { recursive: true, force: true });
}

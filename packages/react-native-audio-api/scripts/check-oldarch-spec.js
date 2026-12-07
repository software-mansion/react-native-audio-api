#!/usr/bin/env node
// Verifies that the checked-in old-architecture TurboModule spec
// (android/src/oldarch/NativeAudioAPIModuleSpec.java) declares the same methods as the
// TypeScript spec, in the same order, with the same synchronous/asynchronous kind.
//
// Codegen regenerates the new-architecture spec from TypeScript on every build, but nothing
// regenerates the old-architecture copy, and Gradle only compiles it with
// `newArchEnabled=false`. A method added to TypeScript alone builds fine on the new
// architecture and breaks the old one (`override` of a method the base class lacks).

const fs = require('fs');
const path = require('path');

const packageDir = path.resolve(__dirname, '..');
const tsSpecFile = 'src/react-native/specs/NativeAudioAPIModule.ts';
const javaSpecFile = 'android/src/oldarch/NativeAudioAPIModuleSpec.java';

// "name:sync" or "name:async" per method; a method is synchronous when it returns a value
// other than a Promise.
function tsMethods() {
  const source = fs.readFileSync(path.join(packageDir, tsSpecFile), 'utf8');
  const body = source.match(/interface Spec extends TurboModule \{([\s\S]*?)\n\}/)[1];
  return [...body.matchAll(/^\s*(\w+)\(([\s\S]*?)\):\s*([^;]+);/gm)].map(([, name, , returnType]) => {
    const isSync = !/^Promise</.test(returnType.trim()) && returnType.trim() !== 'void';
    return `${name}:${isSync ? 'sync' : 'async'}`;
  });
}

function javaMethods() {
  const source = fs.readFileSync(path.join(packageDir, javaSpecFile), 'utf8');
  return [...source.matchAll(/@ReactMethod(\(isBlockingSynchronousMethod = true\))?[\s\S]*?public abstract \S+ (\w+)\(/g)].map(
    ([, sync, name]) => `${name}:${sync ? 'sync' : 'async'}`
  );
}

const expected = tsMethods();
const actual = javaMethods();

if (expected.join() !== actual.join()) {
  const missing = expected.filter((method) => !actual.includes(method));
  const extra = actual.filter((method) => !expected.includes(method));
  console.error(`❌ ${javaSpecFile} is out of sync with ${tsSpecFile}.`);
  if (missing.length > 0) console.error(`   Missing or of the wrong kind: ${missing.join(', ')}`);
  if (extra.length > 0) console.error(`   Not in the TypeScript spec: ${extra.join(', ')}`);
  if (missing.length === 0 && extra.length === 0) console.error('   Same methods, different order.');
  console.error('   Mirror the TypeScript spec by hand: a synchronous method takes');
  console.error('   @ReactMethod(isBlockingSynchronousMethod = true), an async one a Promise parameter.');
  process.exit(1);
}

console.log(`✅ ${javaSpecFile} matches ${tsSpecFile} (${expected.length} methods).`);

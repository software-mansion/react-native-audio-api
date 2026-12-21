#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

REPO_ROOT="$(cd "$SCRIPT_DIR/../../../../.." && pwd)"
PACKAGE_DIR="$(cd "$SCRIPT_DIR/../../.." && pwd)"
WORKLETS_DB="$REPO_ROOT/packages/react-native-audio-worklets/compile_commands.json"

# --package-only: write only this package's database (build/), not the one at the repo
# root. For clang-tidy, which lints both packages at once: they would overwrite each
# other's entries there.

# --clean: refresh the real Pods/Gradle builds this script depends on before
# regenerating. Slow — only needed after native deps/config actually change.
if [[ "${1:-}" == "--clean" ]]; then
  (cd "$REPO_ROOT/apps/fabric-example/ios" && pod deintegrate && pod install)
  (cd "$REPO_ROOT" && pnpm --filter react-native-audio-api build:android)
fi

# FfmpegDecoder needs the FFmpeg headers, which a fresh clone lacks.
bash "$PACKAGE_DIR/scripts/download-prebuilt-binaries.sh" headers

cmake -B build .
if [[ "${1:-}" == "--package-only" ]]; then
  exit 0
fi
cp build/compile_commands.json "$REPO_ROOT/compile_commands.json"

# Preserve worklets entries in the root DB (clangd is pinned to the repo root).
if [[ -f "$WORKLETS_DB" ]]; then
  python3 - <<PY
import json
from pathlib import Path

repo_root = Path("$REPO_ROOT")
root_db = repo_root / "compile_commands.json"
worklets_db = Path("$WORKLETS_DB")
worklets_prefix = str(worklets_db.parent.resolve())

by_file = {e["file"]: e for e in json.loads(root_db.read_text())}
for entry in json.loads(worklets_db.read_text()):
    by_file[entry["file"]] = entry
root_db.write_text(json.dumps(list(by_file.values()), indent=2) + "\n")
print(f"Preserved worklets entries in {root_db} (total {len(by_file)})")
PY
fi

# Merge in Android compile commands Gradle already produced under android/.cxx
# — those sources need the NDK's own clang++ (--target/--sysroot), which this
# CMakeLists.txt can't reproduce safely with the host compiler. Requires
# having built the Android app (or opened it in Android Studio) once.
python3 - <<PY
import json
import re
import shlex
import subprocess
from pathlib import Path

repo_root = Path("$REPO_ROOT")
package_dir = Path("$PACKAGE_DIR")
root_db = repo_root / "compile_commands.json"

# Only real CMake build dirs: android/.cxx/tools/ holds bare copies of the database
# without the ninja deps log used below.
android_dbs = [db for db in package_dir.glob("android/.cxx/*/*/arm64-v8a/compile_commands.json")
               if (db.parent / "CMakeCache.txt").is_file()]
if not android_dbs:
    print("No Android compile_commands.json found under android/.cxx — build the Android app once to populate it.")
else:
    newest = max(android_dbs, key=lambda p: p.stat().st_mtime)
    entries = json.loads(newest.read_text())

    # Gradle reports the library either through a node_modules symlink or,
    # when autolinking registers the realpath, through packages/ directly.
    # Normalise to the real path so clangd matches the files open in the editor.
    node_modules_dir = re.compile(r"[^\s\"']*/node_modules/react-native-audio-api(?=/)")
    real_dir = str(package_dir)

    by_file = {e["file"]: e for e in json.loads(root_db.read_text())}
    merged = 0
    for entry in entries:
        entry["file"] = node_modules_dir.sub(real_dir, entry["file"])
        entry["command"] = node_modules_dir.sub(real_dir, entry["command"])
        if not entry["file"].startswith(real_dir + "/"):
            continue
        by_file[entry["file"]] = entry
        merged += 1

    # Headers outside the repo (oboe/fbjni/jsi prefab AARs in the Gradle cache, NDK
    # sysroot) have no entry, so clangd infers flags for them from the nearest
    # project file — an iOS .mm — and fails on the first Android include. Give each
    # header the Android build used the command of a source that included it, as
    # recorded in ninja's deps log. libc++ is left out: ~900 more entries for the
    # background index to parse, and it is the same headers iOS uses.
    build_dir = newest.parent
    cache = (build_dir / "CMakeCache.txt").read_text()
    ninja = re.search(r"^CMAKE_MAKE_PROGRAM:[^=]*=(.*)$", cache, re.M)
    ninja = ninja.group(1) if ninja else "ninja"
    deps = subprocess.run([ninja, "-C", str(build_dir), "-t", "deps"],
                          capture_output=True, text=True)
    if deps.returncode != 0:
        print(f"Skipped Android header entries: {ninja} -t deps failed: {deps.stderr.strip()}")
    else:
        by_output = {}
        for entry in entries:
            args = shlex.split(entry["command"])
            if "-o" in args:
                by_output[args[args.index("-o") + 1]] = (entry, args)
        added = 0
        includer = None
        for line in deps.stdout.splitlines():
            if not line.startswith(" "):
                includer = by_output.get(line.split(":", 1)[0])
                continue
            header = line.strip()
            if (not header or includer is None or header in by_file
                    or header.startswith(str(repo_root) + "/") or "/c++/v1/" in header):
                continue
            entry, args = includer
            source = args.index("-c")
            cmd = [a for i, a in enumerate(args[:source])
                   if a != "-o" and (i == 0 or args[i - 1] != "-o")]
            by_file[header] = {
                "directory": entry["directory"],
                "file": header,
                "command": shlex.join(cmd + ["-x", "c++-header", "-c", header]),
            }
            added += 1
        print(f"Added {added} Android header entries from the ninja deps log")

    root_db.write_text(json.dumps(list(by_file.values()), indent=2) + "\n")
    print(f"Merged {merged} Android entries from {newest} (total {len(by_file)})")
PY

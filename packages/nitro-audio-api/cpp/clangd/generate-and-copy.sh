#!/bin/bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PACKAGE_DIR="$(cd "$SCRIPT_DIR/../.." && pwd)"
REPO_ROOT="$(cd "$PACKAGE_DIR/../.." && pwd)"

python3 - <<PY
import json
import re
import subprocess
import sys
from pathlib import Path

repo_root = Path("$REPO_ROOT")
package_dir = Path("$PACKAGE_DIR")
audio_api_dir = repo_root / "packages/react-native-audio-api"
root_db = repo_root / "compile_commands.json"

builds = list(repo_root.glob("apps/nitro-example/.nitro/android/cxx/*/*/arm64-v8a/compile_commands.json"))
if not builds:
    print("No Android build of apps/nitro-example found — build it once to add the Nitro files.")
    sys.exit()

newest = max(builds, key=lambda p: p.stat().st_mtime)
entries = []
for entry in json.loads(newest.read_text()):
    file = entry["file"]
    if file.startswith(f"{package_dir}/") and not file.startswith(f"{package_dir}/shared/") and Path(file).exists():
        # "Go to definition" then opens the original file instead of its link in shared/.
        entry["command"] = entry["command"].replace(f"{package_dir}/shared/", f"{audio_api_dir}/")
        entries.append(entry)

if sys.platform == "darwin":
    # Xcode writes no compile commands, so reuse the include paths that aren't Android's.
    installer = next(e for e in entries if e["file"].endswith("/HybridAudioAPIInstaller.cpp"))
    includes = [i for i in re.findall(r"-I\S+", installer["command"]) if "/android/" not in i]
    sdk = subprocess.check_output(["xcrun", "--sdk", "iphonesimulator", "--show-sdk-path"], text=True).strip()

    for file in sorted([*package_dir.glob("apple/*.hpp"), *package_dir.glob("apple/*.mm")]):
        entries.append({
            "directory": str(package_dir),
            "file": str(file),
            "arguments": [
                "clang++", "-x", "objective-c++", "-std=c++20", "-fobjc-arc",
                "-target", "arm64-apple-ios16.0-simulator", "-isysroot", sdk,
                *includes,
                f"-I{package_dir}/apple",
                f"-I{package_dir}/nitrogen/generated/apple/c++/include",
                f"-I{audio_api_dir}/ios",
                "-c", str(file),
            ],
        })

others = [e for e in json.loads(root_db.read_text()) if not e["file"].startswith(f"{package_dir}/")]
root_db.write_text(json.dumps(others + entries, indent=2) + "\n")
print(f"Added {len(entries)} Nitro entries from {newest} (total {len(others) + len(entries)})")
PY

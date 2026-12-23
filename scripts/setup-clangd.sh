#!/bin/bash
# Writes compile_commands.json in the repo root, for clangd. `--clean` also reinstalls Pods and
# rebuilds the Android library first.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")/../packages"

# The first script creates the file, the others add to it.
bash react-native-audio-api/common/cpp/clangd/generate-and-copy.sh "$@"
bash react-native-audio-worklets/common/cpp/clangd/generate-and-copy.sh
bash nitro-audio-api/cpp/clangd/generate-and-copy.sh

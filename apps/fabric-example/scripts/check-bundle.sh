#!/bin/bash
# Bundles the JS for one platform (ios|android) like device and release builds do;
# CI's debug simulator and emulator builds skip this step.
set -euo pipefail

output_dir=$(mktemp -d)
trap 'rm -rf "$output_dir"' EXIT

react-native bundle --platform "$1" --dev false --entry-file index.js \
  --bundle-output "$output_dir/bundle.js"

#!/bin/bash
# Runs on `pnpm install`, and when npm packs or publishes the package.
set -euo pipefail

node scripts/shared-sources.mjs link
nitrogen
pnpm build

# npm leaves links out of a package. `postpack` puts them back.
if [[ "${npm_command:-}" == pack || "${npm_command:-}" == publish ]]; then
  cp ../../LICENSE ./LICENSE
  node scripts/shared-sources.mjs copy
fi

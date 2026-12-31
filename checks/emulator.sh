#!/usr/bin/env bash
# Disposable card, emulated USB transport and an offline instrument only.
set -euo pipefail
: "${SDK:?Path to Digikit 0.17.3}"
: "${BS_MODULES:?Directory of already built test services and modules}"
export BS_ROOT="$(cd "$(dirname "$0")/.." && pwd)"
tmp=$(mktemp -d)
tmp=$(cd "$tmp" && pwd)
cd "$SDK"
export GIT_ALLOW_PROTOCOL=file DIGI_EMU_PGO=0
ln -s "$SDK/node_modules" "$tmp/node_modules"
cp "$BS_ROOT/checks/transfer.test.ts" "$tmp/transfer.test.ts"
cat > "$tmp/config.mts" <<EOF
import base from '$SDK/tests/regression/vitest.config.ts';
import { defineConfig } from 'vitest/config';
export default defineConfig({
  root: '$tmp', cacheDir: '$tmp/cache', resolve: base.resolve,
  test: { setupFiles: ['$SDK/tests/regression/setup-temp.ts'], include: ['transfer.test.ts'],
  maxWorkers: 1, testTimeout: 3600000, hookTimeout: 3600000, reporters: ['default'] }
});
EOF
mise exec -- node tools/nx/daemon-env.mjs -- pnpm exec vitest run --config "$tmp/config.mts"

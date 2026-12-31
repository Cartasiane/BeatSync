#!/usr/bin/env bash
# SPDX-License-Identifier: AGPL-3.0-or-later
# Quick, local checks only. No browser, MIDI, audio output or network.
set -euo pipefail
cd "$(dirname "$0")/.."
node --test checks/*.test.cjs
python3 tools/package.py --check
if [[ -n "${SDK:-}" ]]; then
  tmp="$(mktemp -d)"
  trap 'rm -f "$tmp/host" "$tmp/clock"; rmdir "$tmp"' EXIT
  mod=modules/tool/tak/beatsync
  flags=(-std=c11 -O2 -Wall -Wextra -Werror -I"$SDK/sdk/include" -I"$mod/tests")
  "${CC:-cc}" "${flags[@]}" -fsanitize=address,undefined -fno-sanitize-recover=all \
    "$mod/tests/beatsync-host.c" "$mod/src/detector.c" -lm -o "$tmp/host"
  "$tmp/host"
  "${CC:-cc}" "${flags[@]}" checks/preview-host.c "$mod/src/detector.c" -lm -o "$tmp/clock"
  node checks/long-clock.cjs "$tmp/clock"
else
  echo "Set SDK to also check the C module and compare the native and browser clocks."
fi

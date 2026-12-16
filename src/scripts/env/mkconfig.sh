#!/bin/zsh
# Generates src/scripts/env/vroom.config from allnoconfig + vroom-min.config + vroom-trim.config.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/../../.." && pwd)"
source "$ROOT/src/scripts/env/macos-env.sh"
O="$ROOT/work/build-cfggen"
rm -rf "$O"
cd "$ROOT/work/linux"
kmake O="$O" RUSTC=/usr/bin/false allnoconfig >/dev/null
./scripts/kconfig/merge_config.sh -m -O "$O" "$O/.config" \
  "$ROOT/src/scripts/env/vroom-min.config" "$ROOT/src/scripts/env/vroom-trim.config" >/dev/null 2>&1
kmake O="$O" RUSTC=/usr/bin/false olddefconfig >/dev/null
cp "$O/.config" "$ROOT/src/scripts/env/vroom.config"
grep -c '=y' "$ROOT/src/scripts/env/vroom.config" | sed 's/^/inbyggda: /'

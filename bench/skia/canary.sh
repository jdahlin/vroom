#!/bin/sh
# bench/skia/canary.sh: Skia's src/core (232 TUs of work/skia-src/skia/out/vcc)
# as the canary of -fcxx-header-units (doc/PLAN-header-units.md): every TU's
# syntax tree and analysis byte-identical with and without (hashes, one
# vpp --batch per side), then preprocessing+parsing instructions per side.
#   bench/skia/canary.sh [VPP]
set -e
B=$(cd "$(dirname "$0")/../.." && pwd)
MAIN=${B%%/.claude/*}
VPP=${1:-$B/build/linux/src/vpp}
OUT=$MAIN/work/skia-src/skia/out/vcc
H=$B/bench/build/header-units.py
cd "$OUT"
[ -f compile_commands.json ] || "$B/build/linux/src/vbuild" -t compdb > compile_commands.json
for d in syntax analysis; do
    VPP=$VPP python3 "$H" . -j 6 --dump $d --rounds 1 --hash --match src/core/ |
        grep -E "TUs,|differ"
done
J=$(mktemp)
python3 - "$B" > "$J" <<'P'
import importlib.util, sys
spec = importlib.util.spec_from_file_location('t', sys.argv[1] + '/bench/build/tu-overlap.py')
t = importlib.util.module_from_spec(spec); spec.loader.exec_module(t)
for e in t.load_compdb('.'):
    if e['file'].endswith('.cpp') and 'src/core/' in e['file']:
        cmd, _ = t.pp_command(t.split_command(e), e['file'], 'clang')
        print('\x1f'.join(['x.i'] + cmd[1:-5] + ['-fsyntax-only', '-fcxx-dump=parser-stats', 'UNITS', e['file']]))
P
for opt in -fno-cxx-header-units -fcxx-header-units; do
    sed "s/UNITS/$opt/" "$J" > "$J.$opt"
    perf stat -x, -e instructions:u "$VPP" --batch "$J.$opt" -j 1 2>&1 >/dev/null |
        awk -F, -v o=$opt '/instructions/ {printf "preprocessing+parsing %-22s %6.1f G\n", o, $1/1e9}'
    rm -f "$J.$opt"
done
rm -f "$J"

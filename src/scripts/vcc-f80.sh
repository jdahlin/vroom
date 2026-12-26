#!/bin/sh
# vcc-f80.sh [N]: common/softfloat.h's x87 extended folding against this host's x87
# long double (src/test/f80/f80host.c); x86-64 hosts only.
set -e
B=$(dirname "$0")/../..
O=${TMPDIR:-/tmp}/vcc-f80.$$
trap 'rm -f "$O"' EXIT
${CLANG:-clang} -x c -O2 -o "$O" "$B/src/test/f80/f80host.c" "$B/src/common/fail.cpp" "$B/src/port/failure.cpp" -I "$B/src/include" -I "$B/src/include/host-posix"
"$O" "$@"

#!/bin/sh
# The files of src/ that some build compiles as C, one per line from the top
# of the checkout: the fuzz targets' sources (compiled as C++ by src/CMakeLists.txt), the
# unit tests of the unit-common-* CMake tests and every header they include.  A
# rewrite to C++ syntax leaves them alone (vcc-rewrite --exclude=FILE).
#
#   src/tools/refactor/c-compiled-files.sh > FILE
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
cd "$top/src"
tmp=$(mktemp)
trap 'rm -f "$tmp"' EXIT
cat > "$tmp" <<'MK'
include Makefile
c-compiled-files:
	@echo $(pp_SRC) frontend/pp/dircache.cpp $(LEX_SRC) $(LIB_SRC) common/fail.cpp
	@echo $(FUZZ_CFLAGS)
MK
make -s -f "$tmp" c-compiled-files > "$tmp.out"
files=$(sed -n 1p "$tmp.out")
flags=$(sed -n 2p "$tmp.out")
rm -f "$tmp.out"
# shellcheck disable=SC2086
eval clang -x c -MM $flags $files test/fuzz/*.c test/common/*.c -Itest/common |
	tr ' \\' '\n\n' | grep -E '\.(c|cpp|h|inc)$' |
	while read -r f; do realpath --relative-to="$top" "$f"; done |
	grep '^src/' | LC_ALL=C sort -u

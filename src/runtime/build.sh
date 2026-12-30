#!/bin/sh
# Build libvccrt.a, vcc's run-time support library for x86_64-w64-mingw32
# (src/runtime/, doc/PLAN-win64.md step WIN7R), into OUTDIR.
#
#   sh src/runtime/build.sh OUTDIR      (cmake --build --preset vcc --target vccrt: OUTDIR = $(OUT)/vccrt)
#
# Parameters (environment):
#   CC      the compiler for the target.  Default: vcc itself, VCC_BIN's
#           v++ --target=x86_64-w64-mingw32 (its -c writes the COFF object
#           and assembles stack-probe.S with vcc's own assembler), so the
#           library is built with no LLVM tool at all.  CC="clang
#           --target=x86_64-w64-mingw32" builds the reference (vccrt-test.py
#           compares helpers, not builds).  The sources are the C subset vcc
#           compiles: GNU C11 with __int128, _Float16 and __float128, no
#           intrinsics, no inline asm.
#   AR      the archiver (default: `ar` from PATH; llvm-ar works too).
#   CFLAGS  extra flags.
#   SRC     the sources (default: every .c and .S here but arm64's, NAME-arm64.S).
#
# The library must need nothing outside itself: the sources use no operation
# a compiler for the target lowers to one of these helpers (no 128-bit
# division, no __int128 <-> floating conversion, no __float128 arithmetic),
# and -ffreestanding -fno-builtin keeps memcpy/memset calls out.
# -ffreestanding also leaves the unwind tables out, which an exception needs to
# pass the frames of seh-handler.c: they are asked for.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
out=${1:?usage: build.sh OUTDIR}
mkdir -p "$out/obj"
bin=${VCC_BIN:-$(cd "$out/.." && pwd)}
if [ -z "${CC:-}" ]; then
	if [ ! -x "$bin/v++" ]; then
		echo "build.sh: no $bin/v++ (cmake --build --preset vcc, set VCC_BIN, or CC=...)" >&2
		exit 1
	fi
	CC="$bin/v++ --target=x86_64-w64-mingw32"
fi
CFLAGS=${CFLAGS:-}
SRC=${SRC:-$(cd "$here" && ls *.c *.S 2>/dev/null | grep -v -e '-arm64\.' || true)}
AR=${AR:-ar}
objs=
for f in $SRC; do
	o="$out/obj/${f%.*}.o"
	# shellcheck disable=SC2086
	$CC -O2 -ffreestanding -fasynchronous-unwind-tables -fno-builtin -fno-stack-protector -ffp-contract=off -nostdinc -I "$here" \
		-Wall -Wextra -Werror $CFLAGS -c "$here/$f" -o "$o"
	objs="$objs $o"
done
rm -f "$out/libvccrt.a.tmp"
# shellcheck disable=SC2086
$AR rcsD "$out/libvccrt.a.tmp" $objs 2>/dev/null || $AR rcs "$out/libvccrt.a.tmp" $objs # D (deterministic) is GNU and llvm-ar; Xcode's ar has none
mv "$out/libvccrt.a.tmp" "$out/libvccrt.a"

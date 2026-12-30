#!/bin/sh
# Tools for the macOS premerge job (GitHub's macos-15 arm64 runner, no
# container: macOS runners aren't containerized, so this installs with
# Homebrew instead of building a pinned image).  The same clang major as
# .github/ci/setup-debian.sh's apt.llvm.org package, kept out of the way of Xcode's
# own clang (the harnesses read $LLVM, set below to Homebrew's llvm prefix).
#
#   .github/ci/setup-macos.sh    llvm (Homebrew), cmake, ninja, ccache, qemu
#
# Under Actions it also sets the step output `toolfp` (as setup-debian.sh:
# a hash of tool versions for the cache keys in .github/workflows/macos.yml).
set -eu
LLVM_MAJOR=${LLVM_MAJOR:-23}

# Homebrew is preinstalled on GitHub's macOS runners; llvm and the other
# tools usually are too (the base image), so this mostly confirms versions
# rather than downloading anything.
brew list llvm >/dev/null 2>&1 || brew install llvm
brew list cmake >/dev/null 2>&1 || brew install cmake
brew list ninja >/dev/null 2>&1 || brew install ninja
brew list ccache >/dev/null 2>&1 || brew install ccache
# src/scripts/vcc-ctests.py runs the AArch64 ELF programs of the C suites in qemu
brew list qemu >/dev/null 2>&1 || brew install qemu
# the oracle linker of those suites: Homebrew's llvm has no ld.lld (CI log:
# /opt/homebrew/opt/llvm/bin/ld.lld missing), the lld formula provides it
brew list lld >/dev/null 2>&1 || brew install lld
LLD_PREFIX=$(brew --prefix lld)
[ -x "$LLD_PREFIX/bin/ld.lld" ] || {
	echo "setup-macos.sh: no ld.lld in $LLD_PREFIX/bin" >&2
	exit 1
}

LLVM_PREFIX=$(brew --prefix llvm)
case "$($LLVM_PREFIX/bin/clang --version | head -1)" in
*"version $LLVM_MAJOR."*) ;;
*)
	echo "setup-macos.sh: $LLVM_PREFIX/bin/clang is not major $LLVM_MAJOR: $($LLVM_PREFIX/bin/clang --version | head -1)" >&2
	exit 1
	;;
esac

# The Darwin system-directory list vcc's own driver uses at run time
# (sysdirs_darwin in include/frontend/pp/predef-data.h) is generated once from
# gen-ppdata.sh's host and bakes in that host's exact Homebrew llvm Cellar
# path (.../Cellar/llvm/X.Y.Z/lib/clang/N/include); Homebrew bumps the patch
# version routinely, so a runner's installed llvm is rarely bit-for-bit the
# one the table was generated from.  Rather than regenerate the table per
# runner, symlink the baked-in path to this runner's real resource include
# dir when they differ, so a vcc built here (and later self-hosted) finds
# stdarg.h and friends where it expects them.
root=$(cd "$(dirname "$0")/../.." && pwd)
baked=$(grep -m1 'Cellar/llvm/[0-9.]*/lib/clang/[0-9]*/include' "$root/src/include/frontend/pp/predef-data.h" | grep -o '/opt/homebrew/Cellar/llvm/[0-9.]*/lib/clang/[0-9]*/include' || true)
real=$("$LLVM_PREFIX/bin/clang" -print-resource-dir)/include
if [ -n "$baked" ] && [ "$baked" != "$real" ] && [ ! -e "$baked" ]; then
	mkdir -p "$(dirname "$baked")"
	[ -L "$baked" ] && rm "$baked" # dangling link of an earlier run
	ln -s "$real" "$baked"
	echo "setup-macos.sh: symlinked $baked -> $real"
fi

if [ -n "${GITHUB_ENV:-}" ]; then
	echo "LLVM=$LLVM_PREFIX" >> "$GITHUB_ENV"
	echo "$LLVM_PREFIX/bin" >> "$GITHUB_PATH"
	echo "$LLD_PREFIX/bin" >> "$GITHUB_PATH"
fi

if [ -n "${GITHUB_OUTPUT:-}" ]; then
	fp=$( {
		cat "$0"
		"$LLVM_PREFIX/bin/clang" --version
		"$LLD_PREFIX/bin/ld.lld" --version
		sw_vers
	} 2>&1 | shasum -a 256 | cut -c1-16)
	echo "toolfp=$fp" >> "$GITHUB_OUTPUT"
	echo "tool fingerprint $fp"
fi

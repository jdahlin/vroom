#!/bin/sh
# Build vcc-rewrite (a developer tool, links clang) into build/refactor/.
# Needs clang's C++ headers: from libclang-23-dev, or, without root,
#   cd build/clang-dev && apt-get download libclang-23-dev && dpkg-deb -x libclang-23-dev_*.deb root
# Links the installed libclang-cpp.so.23.1 and libLLVM.
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
llvm=${LLVM:-/usr/lib/llvm-23}
inc=$llvm/include
if [ ! -d "$inc/clang/Tooling" ]; then
	# this checkout's build/clang-dev, else the main checkout's (worktrees share it)
	main=$(cd "$(git -C "$top" rev-parse --git-common-dir)/.." && pwd)
	for d in "$top/build/clang-dev" "$main/build/clang-dev"; do
		[ -d "$d/root$llvm/include/clang/Tooling" ] && extra="-I$d/root$llvm/include" && break
	done
	[ -n "$extra" ] || { echo "build.sh: no clang headers (see the comment at the top)" >&2; exit 1; }
fi
mkdir -p "$top/build/refactor"
exec ${CXX:-clang++-23} -std=c++17 -O1 -fno-rtti $extra -I$inc \
	"$top/src/tools/refactor/vcc-rewrite.cpp" -o "$top/build/refactor/vcc-rewrite" \
	$llvm/lib/libclang-cpp.so.* -L$llvm/lib -lLLVM -Wl,-rpath,$llvm/lib

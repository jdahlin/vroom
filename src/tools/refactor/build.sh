#!/bin/sh
# Build vcc-rewrite (a developer tool, links clang) into build/refactor/.
# Needs clang's C++ headers: from libclang-23-dev, or, without root,
#   cd build/clang-dev && apt-get download libclang-23-dev && dpkg-deb -x libclang-23-dev_*.deb root
# Links the installed libclang-cpp.so.23.1 and libLLVM.
set -e
top=$(cd "$(dirname "$0")/../../.." && pwd)
llvm=/usr/lib/llvm-23
inc=$llvm/include
if [ ! -d "$inc/clang/Tooling" ]; then
	inc2=$top/build/clang-dev/root$llvm/include
	[ -d "$inc2/clang/Tooling" ] || { echo "build.sh: no clang headers (see the comment at the top)" >&2; exit 1; }
	extra="-I$inc2"
fi
mkdir -p "$top/build/refactor"
exec ${CXX:-clang++-23} -std=c++17 -O1 -fno-rtti $extra -I$inc \
	"$top/src/tools/refactor/vcc-rewrite.cpp" -o "$top/build/refactor/vcc-rewrite" \
	$llvm/lib/libclang-cpp.so.23.1 -L$llvm/lib -lLLVM -Wl,-rpath,$llvm/lib

#!/bin/sh
# msvc-libcxx-headers.sh OUT: libc++'s headers (the installed LLVM's, /usr/lib/llvm-23/include/c++/v1) for the
# x86_64-pc-windows-msvc target in OUT/v1: the same files with a __config_site that selects the Microsoft ABI and
# Win32 threads and leaves out what needs the library (localization, filesystem, random_device, time zones).
# OUT/../msvc-clang-include is clang's resource headers, which vxx-self.exe reads on Windows.
set -eu
out=${1:?usage: msvc-libcxx-headers.sh OUT}
src=${LIBCXX_INCLUDE:-/usr/lib/llvm-23/include/c++/v1}
clang=${MSVC_CLANG_INCLUDE:-/usr/lib/llvm-23/lib/clang/23/include}
rm -rf "$out"; mkdir -p "$out"
cp -r "$src" "$out/v1"
chmod -R u+w "$out/v1"
sed -i \
    -e 's/^#define _LIBCPP_ABI_FORCE_MICROSOFT 0/#define _LIBCPP_ABI_FORCE_MICROSOFT 1/' \
    -e 's/^#define _LIBCPP_HAS_THREAD_API_WIN32 0/#define _LIBCPP_HAS_THREAD_API_WIN32 1/' \
    -e 's|^/\* #undef _LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS \*/|#define _LIBCPP_DISABLE_VISIBILITY_ANNOTATIONS|' \
    -e 's/^#define _LIBCPP_HAS_FILESYSTEM 1/#define _LIBCPP_HAS_FILESYSTEM 0/' \
    -e 's/^#define _LIBCPP_HAS_RANDOM_DEVICE 1/#define _LIBCPP_HAS_RANDOM_DEVICE 0/' \
    -e 's/^#define _LIBCPP_HAS_LOCALIZATION 1/#define _LIBCPP_HAS_LOCALIZATION 0/' \
    -e 's/^#define _LIBCPP_HAS_TIME_ZONE_DATABASE 1/#define _LIBCPP_HAS_TIME_ZONE_DATABASE 0/' \
    "$out/v1/__config_site"
rm -rf "$(dirname "$out")/msvc-clang-include"
cp -r "$clang" "$(dirname "$out")/msvc-clang-include"

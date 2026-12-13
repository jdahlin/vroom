#!/bin/sh
# Every type and enumerator of src/ to CamelCase, on a clean tree
# (doc/vref.md, "Every type to CamelCase"): rename-symbol, the one collision
# it does not see, then what clang still reports.  Rerun on a newer main
# instead of merging an applied rename.
set -e
cd "$(git rev-parse --show-toplevel)"
git diff --quiet HEAD || { echo "rename-camel: the tree has changes" >&2; exit 1; }
(cd src && cmake --preset vcc >/dev/null && cmake --build --preset vcc && cmake --build --preset vcc --target compile-commands)
out=build/linux/rename-camel
mkdir -p $out
build/linux/src/vpp --rename-symbol --types --enumerators --no-verify \
    --under src --commands build/linux/src/compile_commands.json \
    -isystem /usr/lib/llvm-23/include/c++/v1 \
    -isystem /usr/lib/llvm-23/lib/clang/23/include \
    -isystem /usr/include/x86_64-linux-gnu -isystem /usr/include \
    > $out/rename.patch 2> $out/left-alone.txt
git apply $out/rename.patch
# the constant CXX_PREFIX_MESSAGE would take the struct's new name
sed -i -E '/^ *CxxPrefixMessage = /s/CxxPrefixMessage/CxxPrefixMessageBytes/; s/vccd::CxxPrefixMessage\]/vccd::CxxPrefixMessageBytes]/' \
    src/server/cxx-prefix-worker.cpp
for i in 1 2 3 4 5; do
    src/tools/refactor/rename-fixup.py > $out/fixup.log
    if grep -q '^fixed 0 ' $out/fixup.log; then
        break
    fi
done
git diff --name-only -- '*.cpp' '*.h' | xargs clang-format-23 -i
cat $out/fixup.log
grep -q ' errors 0$' $out/fixup.log

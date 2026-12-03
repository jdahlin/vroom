#!/bin/sh
# bench/v8/vcc-toolchain.sh REAL DIR: make DIR a clang toolchain for V8's GN
# build (clang_base_path="DIR") whose clang and clang++ are bench/v8/vcc-cc.py
# and whose other tools and lib/ are REAL's (the clang toolchain V8 builds
# with).  Then: gn gen out/vcc with clang_base_path=DIR; ninja -C out/vcc d8.
set -e
real=$(cd "$1" && pwd); dir=$2
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "$dir/bin"
ln -sfn "$real" "$dir/real"
ln -sfn "$real/lib" "$dir/lib"
for f in "$real"/bin/*; do
    ln -sfn "$f" "$dir/bin/$(basename "$f")"
done
for f in clang clang++; do
    rm -f "$dir/bin/$f"
    ln -s "$here/vcc-cc.py" "$dir/bin/$f"
done
echo "$dir: clang, clang++ -> $here/vcc-cc.py"

#!/bin/sh
# fetch-testsuites.sh: download the external C compiler test suites into
# work/testsuites/NAME (git-ignored; too large to vendor like gcc-torture).
#
#   src/scripts/fetch-testsuites.sh [NAME...]    # default: all
#
# Each is a shallow (sparse where large) clone at the commit pinned below;
# --head fetches the upstream tip instead (then update the pins); --vtest PROG
# is the vtest that writes the examples (default build/linux/src/vtest).
# work/testsuites/MANIFEST lists name, url, commit and file counts.
# Nothing downloaded is built or run by this script.
#
#   src/scripts/fetch-testsuites.sh llvm-mingw   # not part of the default set
#   src/scripts/fetch-testsuites.sh spec         # nor is this
#   src/scripts/fetch-testsuites.sh rust-src     # nor is this
#
# spec is what the C++ front end is checked against, generated into
# work/spec/ (src/scripts/paths.py SPEC) because neither text has a licence that
# lets us redistribute it: cxx-spec/, the C++20 draft (cplusplus/draft at tag
# $CXX_DRAFT_TAG) as Markdown by src/scripts/cxx-spec.py, and itanium-abi-*.md
# from the itanium-abi suite by src/scripts/itanium-abi.py, and parse-examples/,
# the standard's examples as parser tests (vtest --gen parse-examples) and as
# conformance tests (vtest --gen spec-examples).  Nothing is done when
# work/spec/STAMP says it was made from the same pins.
#
# llvm-mingw is not a suite but the MinGW-w64 sysroot of doc/PLAN-win64.md
# (headers, UCRT CRT, import libraries, compiler-rt builtins): the pinned
# release tarball, checked against its SHA-256 and unpacked into
# work/llvm-mingw/ (work/ of the main checkout when run in a git worktree);
# nothing is done when it is already there.
#
# rust-src is the source of Rust 1.49's library, of which the Rust front end
# compiles core's files (doc/PLAN-rust.md): the pinned tarball, checked the
# same way, as the sysroot work/rust-src/rust-src-$RUST_REL/rust-src, with the
# three crates that std uses (at the versions its Cargo.lock names) in vendor/
# there; and that of $RUST_NEWER, the release that the front end follows, which
# has its crates with it.
#
# emscripten and node are the WebAssembly targets' test runtime
# (doc/PLAN-wasm.md W3; `vtest SUITE --target wasm32|wasm64`), not suites:
#   src/scripts/fetch-testsuites.sh emscripten node
# node: the pinned release of nodejs.org (one that runs memory64), SHA-256
# checked, as work/node (bin/node).  emscripten: the pinned emsdk release's
# binaries (storage.googleapis.com, SHA-256 checked) as work/emscripten, then
# the system libraries the tests link, built once with its embuilder for
# wasm32 and wasm64 ($EMSCRIPTEN_LIBS: standalone start-up, libc, malloc,
# wasm setjmp, compiler-rt builtins, libc++abi/libunwind/libc++ with wasm
# exceptions, each also with -pthread); needs python3 and work/node.
# Measured on x86-64: 294 MB to download, 1.5 GB unpacked (the wasm32
# libraries come built, in every variant), about 2 minutes on 4 cores for
# wasm64's; node is 233 MB.  What the
# tests read of it afterwards is emscripten/cache/sysroot (include/ and
# lib/wasm{32,64}-emscripten) and emscripten/src/struct_info_generated*.json;
# bin/ (emscripten's own clang), lib/ and the rest of emscripten/ are only for
# building the libraries; `emscripten-prune` (a third word, after the fetch)
# removes them, as CI's image does.  Nothing is
# done when work/emscripten/STAMP or work/node/STAMP names the same pins.
set -eu
cd "$(dirname "$0")/../.."
head=
vtest=build/linux/src/vtest
while :; do
  case ${1:-} in
  --head) head=1; shift;;
  --vtest) vtest=$2; shift 2;;
  *) break;;
  esac
done

MINGW_REL=20261104
MINGW_NAME=llvm-mingw-$MINGW_REL-ucrt-ubuntu-22.04-x86_64
MINGW_URL=https://github.com/mstorsjo/llvm-mingw/releases/download/$MINGW_REL/$MINGW_NAME.tar.xz
MINGW_SHA256=919380403de87dca3c581c2053230cd298af5e891286628ba0613b7fed370926

RUST_REL=1.49.0
RUST_SHA256=474a0fd0c1da720eb9fa701c73ced702a7599eb265333a18c1b25feeb9566f8e
RUST_CRATES='hashbrown 0.9.0 00d63df3d41950fb462ed38308eea019113ad1508da725bbedcd0fa5a85ef5f7
libc 0.2.79 2448f6066e80e3bfc792e9c98bf705b4b0fc6e8ef5b43e5889aff0eaa9c58743
cfg-if 0.1.10 4785bdd1c96b2a846b2bd7cc02e86b6b3dbf14e7e53446c4f54c92a361040822'

RUST_NEWER=1.101.0
RUST_NEWER_SHA256=3b07a7dead424a5f21ed8a09e5b6547180db934f1236b89ad3cd72a2df677256

# The release whose libc++abi and libunwind speak the protocol of the reference compiler's (clang 23)
# -fwasm-exceptions code: _Unwind_CallPersonality, which 6.0.6 and later replace.
EMSCRIPTEN_REL=6.0.5
EMSCRIPTEN_HASH=dbd755b5da399329c2576f6e3dfa7f419f5d8409
EMSCRIPTEN_SHA256_x86_64=2c5ba39623f3f3a68373a513530530775b6de31cb44be3e672d060137374d460
EMSCRIPTEN_SHA256_aarch64=34c6c24d50c1c8e88e0a33749737234988be19010c9cddcb66dc5bd819b52189
EMSCRIPTEN_LIBS='crt1 crtbegin-mt libstandalonewasm-memgrow-pure libstandalonewasm-mt-memgrow-pure libstubs libc libc-mt
libdlmalloc libdlmalloc-mt libclang_rt.builtins-legacysjlj libclang_rt.builtins-legacysjlj-mt
libc++abi-legacyexcept libc++abi-mt-legacyexcept libunwind-legacyexcept libunwind-mt-legacyexcept
libc++-legacyexcept libc++-mt-legacyexcept libprintf_long_double libprintf_long_double-mt'
NODE_REL=v26.15.1
NODE_SHA256_x86_64=382e7f8a496c242fcfa2063d23d7904cb5b0629a6cb059e26548f047511e41ae
NODE_SHA256_aarch64=47740c479c839dec174bfffccda8207540211c4d33031759fa168472f2fa6420

# work/ of this checkout, or of the main one when this is a git worktree
work_directory() {
  w=work
  if [ ! -d work ] && c=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null); then
    [ -d "$(dirname "$c")/work" ] && w="$(dirname "$c")/work"
  fi
  mkdir -p "$w"
  (cd "$w" && pwd)
}

# $1 the file, $2 its URL, $3 its SHA-256: downloaded unless it is there and right
fetch_checked() {
  if [ ! -f "$1" ] || ! echo "$3  $1" | sha256sum -c --status 2>/dev/null; then
    curl -fsSL --retry 3 -o "$1.part" "$2"
    echo "$3  $1.part" | sha256sum -c --status || { echo "$1: SHA-256 mismatch" >&2; rm -f "$1.part"; exit 1; }
    mv "$1.part" "$1"
  fi
}

fetch_node() {
  w=$(work_directory)
  case "$(uname -m)" in
    x86_64) arch=x64 sha=$NODE_SHA256_x86_64;;
    aarch64|arm64) arch=arm64 sha=$NODE_SHA256_aarch64;;
    *) echo "node: no pinned build for $(uname -m)" >&2; exit 1;;
  esac
  n="node-$NODE_REL-linux-$arch"
  if [ "$(cat "$w/node/STAMP" 2>/dev/null)" = "$n" ]; then
    echo "node $NODE_REL: $w/node (present)"
    return
  fi
  fetch_checked "$w/$n.tar.xz" "https://nodejs.org/dist/$NODE_REL/$n.tar.xz" "$sha"
  rm -rf "$w/node.tmp" "$w/node" && mkdir "$w/node.tmp"
  tar -xJf "$w/$n.tar.xz" -C "$w/node.tmp"
  mv "$w/node.tmp/$n" "$w/node" && rmdir "$w/node.tmp" && rm -f "$w/$n.tar.xz"
  echo "$n" >"$w/node/STAMP"
  echo "node $NODE_REL: $w/node"
}

fetch_emscripten() {
  fetch_node # (emscripten's tools run on it; first: the functions share their variables)
  w=$(work_directory)
  case "$(uname -m)" in
    x86_64) file=wasm-binaries.tar.xz sha=$EMSCRIPTEN_SHA256_x86_64;;
    aarch64|arm64) file=wasm-binaries-arm64.tar.xz sha=$EMSCRIPTEN_SHA256_aarch64;;
    *) echo "emscripten: no pinned build for $(uname -m)" >&2; exit 1;;
  esac
  stamp="emscripten $EMSCRIPTEN_REL $EMSCRIPTEN_HASH $(echo $EMSCRIPTEN_LIBS)"
  d="$w/emscripten"
  if [ "$(cat "$d/STAMP" 2>/dev/null)" = "$stamp" ]; then
    echo "emscripten $EMSCRIPTEN_REL: $d (present)"
    return
  fi
  if [ ! -x "$d/emscripten/embuilder" ] || [ "$(tr -d '"\n' <"$d/emscripten/emscripten-version.txt" 2>/dev/null)" != "$EMSCRIPTEN_REL" ]; then
    t="$w/emscripten-$EMSCRIPTEN_REL.tar.xz"
    fetch_checked "$t" "https://storage.googleapis.com/webassembly/emscripten-releases-builds/linux/$EMSCRIPTEN_HASH/$file" "$sha"
    rm -rf "$d.tmp" "$d" && mkdir "$d.tmp"
    tar -xJf "$t" -C "$d.tmp"
    mv "$d.tmp/install" "$d" && rmdir "$d.tmp" && rm -f "$t"
  fi
  # (written once, before the first build: emscripten empties its cache when its configuration changes)
  printf "LLVM_ROOT = '%s'\nBINARYEN_ROOT = '%s'\nNODE_JS = '%s'\n" "$d/bin" "$d" "$w/node/bin/node" >"$d/emscripten.config"
  # shellcheck disable=SC2086
  EM_CONFIG="$d/emscripten.config" "$d/emscripten/embuilder" build $EMSCRIPTEN_LIBS
  # shellcheck disable=SC2086
  EM_CONFIG="$d/emscripten.config" "$d/emscripten/embuilder" build $EMSCRIPTEN_LIBS --wasm64
  for bits in 32 64; do
    for l in $EMSCRIPTEN_LIBS; do
      case $l in crt*) f=$l.o;; *) f=$l.a;; esac
      [ -f "$d/emscripten/cache/sysroot/lib/wasm$bits-emscripten/$f" ] || { echo "emscripten: $f was not built for wasm$bits" >&2; exit 1; }
    done
  done
  echo "$stamp" >"$d/STAMP"
  echo "emscripten $EMSCRIPTEN_REL: $d (sysroot $d/emscripten/cache/sysroot)"
}

# work/emscripten cut down to what the tests read (see the top of this file):
# 1.5 GB to 73 MB.  The libraries cannot be built again from what is left.
prune_emscripten() {
  d="$(work_directory)/emscripten" s="$d/emscripten/cache/sysroot" k="$d.keep"
  [ -f "$d/STAMP" ] || { echo "emscripten-prune: no $d/STAMP (fetch emscripten first)" >&2; exit 1; }
  [ -d "$d/bin" ] || { echo "emscripten: $d (pruned already)"; return; }
  rm -rf "$k" && mkdir -p "$k/src"
  for bits in 32 64; do
    mkdir -p "$k/lib/wasm$bits-emscripten"
    for l in $EMSCRIPTEN_LIBS; do
      case $l in crt*) f=$l.o;; *) f=$l.a;; esac
      mv "$s/lib/wasm$bits-emscripten/$f" "$k/lib/wasm$bits-emscripten/"
    done
  done
  mv "$s/include" "$k/include"
  mv "$d"/emscripten/src/struct_info_generated*.json "$k/src/"
  mv "$d/STAMP" "$k/"
  rm -rf "$d" && mkdir -p "$s" "$d/emscripten/src"
  mv "$k/lib" "$k/include" "$s/"
  mv "$k"/src/* "$d/emscripten/src/" && rmdir "$k/src"
  mv "$k/STAMP" "$d/" && rmdir "$k"
  echo "emscripten: $d pruned to the sysroot's headers and libraries"
}

wasm_runtime=
for a in "$@"; do
  case $a in emscripten|node|emscripten-prune) wasm_runtime="$wasm_runtime $a";; *) wasm_runtime=; break;; esac
done
if [ -n "$wasm_runtime" ]; then
  for a in $wasm_runtime; do
    case $a in node) fetch_node;; emscripten) fetch_emscripten;; emscripten-prune) prune_emscripten;; esac
  done
  exit 0
fi

if [ "$*" = rust-src ]; then
  w=work
  if [ ! -d work ] && c=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null); then
    [ -d "$(dirname "$c")/work" ] && w="$(dirname "$c")/work"
  fi
  d="$w/rust-src" n="rust-src-$RUST_REL"
  mkdir -p "$d"
  # $1 the archive's name, $2 its URL, $3 its SHA-256
  fetch_rust() {
    if [ ! -f "$d/$1" ] || ! echo "$3  $d/$1" | sha256sum -c --status 2>/dev/null; then
      curl -fsSL --retry 3 -o "$d/$1.part" "$2"
      echo "$3  $d/$1.part" | sha256sum -c --status || { echo "$1: SHA-256 mismatch" >&2; rm -f "$d/$1.part"; exit 1; }
      mv "$d/$1.part" "$d/$1"
    fi
  }
  # $1 the release, $2 how its archive is compressed, $3 the archive's SHA-256
  fetch_library() {
    n="rust-src-$1"
    [ -f "$d/$n/rust-src/lib/rustlib/src/rust/library/core/src/lib.rs" ] && return
    fetch_rust "$n.tar.$2" "https://static.rust-lang.org/dist/$n.tar.$2" "$3"
    rm -rf "$d/$n.tmp" && mkdir "$d/$n.tmp"
    tar -xf "$d/$n.tar.$2" -C "$d/$n.tmp"
    mv "$d/$n.tmp/$n" "$d/$n" && rmdir "$d/$n.tmp"
  }
  fetch_library "$RUST_NEWER" xz "$RUST_NEWER_SHA256"
  fetch_library "$RUST_REL" gz "$RUST_SHA256"
  v="$d/$n/rust-src/lib/rustlib/src/rust/vendor"
  mkdir -p "$v"
  echo "$RUST_CRATES" | while read -r crate version sha; do
    [ -d "$v/$crate" ] && continue
    fetch_rust "$crate-$version.crate" "https://static.crates.io/crates/$crate/$crate-$version.crate" "$sha"
    tar -xzf "$d/$crate-$version.crate" -C "$v"
    mv "$v/$crate-$version" "$v/$crate"
  done
  echo "rust-src $RUST_REL: $d/$n/rust-src"
  echo "rust-src $RUST_NEWER: $d/rust-src-$RUST_NEWER/rust-src"
  exit 0
fi

if [ "$*" = llvm-mingw ]; then
  w=work
  if [ ! -d work ] && c=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null); then
    [ -d "$(dirname "$c")/work" ] && w="$(dirname "$c")/work"
  fi
  d="$w/llvm-mingw"
  if [ -d "$d/$MINGW_NAME/x86_64-w64-mingw32/lib" ]; then
    echo "llvm-mingw $MINGW_REL: $d/$MINGW_NAME (present)"
    exit 0
  fi
  mkdir -p "$d"
  t="$d/$MINGW_NAME.tar.xz"
  if ! echo "$MINGW_SHA256  $t" | sha256sum -c --status 2>/dev/null; then
    curl -fsSL --retry 3 -o "$t.part" "$MINGW_URL"
    echo "$MINGW_SHA256  $t.part" | sha256sum -c --status || { echo "llvm-mingw: SHA-256 mismatch" >&2; rm -f "$t.part"; exit 1; }
    mv "$t.part" "$t"
  fi
  rm -rf "$d/$MINGW_NAME.tmp" && mkdir "$d/$MINGW_NAME.tmp"
  tar -xJf "$t" -C "$d/$MINGW_NAME.tmp"
  mv "$d/$MINGW_NAME.tmp/$MINGW_NAME" "$d/$MINGW_NAME" && rmdir "$d/$MINGW_NAME.tmp"
  echo "llvm-mingw $MINGW_REL: $d/$MINGW_NAME"
  exit 0
fi

# a git worktree has no work/: the main checkout's is the one the harnesses
# read (src/scripts/paths.py WORK)
w=work
if [ ! -d work ] && c=$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null); then
  [ -d "$(dirname "$c")/work" ] && w="$(dirname "$c")/work"
fi
DST=$w/testsuites
mkdir -p "$DST"

CXX_DRAFT_TAG=n4861
spec=
if [ "$*" = spec ]; then
  spec=1
  set -- itanium-abi
fi

# name | url | pinned commit | sparse paths (empty: whole repo)
SUITES='
llvm|https://github.com/llvm/llvm-project.git|bb04dac04a0f9e9b99ffc2e28b4806d4f98e7966|clang/test/C clang/test/Sema clang/test/Preprocessor clang/test/Lexer clang/test/CXX clang/test/Parser clang/test/SemaCXX clang/test/SemaTemplate clang/test/CodeGenCXX clang/test/CodeGen libcxx/test/std libcxx/test/support libcxx/LICENSE.TXT clang/lib/Lex clang/include/clang/Lex clang/utils/ABITest clang/LICENSE.TXT
gcc|https://github.com/gcc-mirror/gcc.git|917da9c6e019407c9d469455ad4c50c062470d6c|gcc/testsuite/gcc.c-torture gcc/testsuite/gcc.dg gcc/testsuite/g++.dg gcc/testsuite/c-c++-common gcc/testsuite/gcc.target/aarch64 gcc/testsuite/lib COPYING3
simdjson|https://github.com/simdjson/simdjson.git|75070390e5a8823046e8b1496a65772d5f49f13a|singleheader jsonexamples LICENSE
streamvbyte|https://github.com/fast-pack/streamvbyte.git|6ac9df7ec17d5f9a4ab0ef1c14d7c59d6a118195|
simdcomp|https://github.com/fast-pack/simdcomp.git|d5301778fe5045ca8099252de5a6ed8016a287df|
c-testsuite|https://github.com/c-testsuite/c-testsuite.git|5c7275656d751de0e68b2d340a95b5681858ed07|
llvm-test-suite|https://github.com/llvm/llvm-test-suite.git|2ecf20c22c4c25051026fa450e0b0beb7d922209|SingleSource MultiSource MicroBenchmarks CTMark CMakeLists.txt cmake tools litsupport lit.cfg lit.site.cfg.in HashProgramOutput.sh utils LICENSE.TXT
csmith|https://github.com/csmith-project/csmith.git|0cdc710315cfee9035e22ef4363ca479270d1934|
yarpgen|https://github.com/intel/yarpgen.git|1adb290f453505838f3aa33dc571f292b0c1810f|
libc-test|https://repo.or.cz/libc-test.git|63e36e934e8f2bedf645303a90b64098e2af6c8f|
chibicc|https://github.com/rui314/chibicc.git|90d1f7f199cc55b13c7fdb5839d1409806633fdb|
cproc|https://github.com/michaelforney/cproc.git|d1c53ddf56571573a7025324c8dd5c6d547a4d1f|
kefir|https://git:public@git.protopopov.lv/kefir.git|7c59547068eaa0723b4db83d3fb70f448b0f0cb1|
itanium-abi|https://github.com/itanium-cxx-abi/cxx-abi.git|fae5e46c86147a457a057c6372fa95ec38209fe8|abi.html abi-eh.html
'

pin() {  # the pinned commit, or HEAD
  if [ -n "$head" ]; then echo HEAD; else echo "$1"; fi
}

fetch() {  # name url rev paths
  name=$1 url=$2 rev=$3 paths=$4 d="$DST/$1"
  if [ ! -d "$d/.git" ]; then
    rm -rf "$d"
    if [ -n "$paths" ]; then
      git clone -q --filter=blob:none --no-checkout --depth 1 "$url" "$d"
    else
      git clone -q --no-checkout --depth 1 "$url" "$d"
    fi
  fi
  # set on every run, so that a path added to the list reaches an existing clone
  [ -z "$paths" ] || git -C "$d" sparse-checkout set --no-cone $(for p in $paths; do printf '/%s ' "$p"; done)
  if [ "$rev" != HEAD ]; then
    git -C "$d" fetch -q --depth 1 origin "$rev"
    git -C "$d" checkout -q --detach "$rev"
  else
    git -C "$d" checkout -q --detach origin/HEAD 2>/dev/null || git -C "$d" checkout -q
  fi
  c=$(git -C "$d" rev-parse HEAD)
  date=$(git -C "$d" log -1 --format=%cs)
  n=$(find "$d" -path "$d/.git" -prune -o -type f -name '*.c' -print | wc -l | tr -d ' ')
  echo "$name $url $c $date c-files=$n"
}

want=" $* "
echo "$SUITES" | while IFS='|' read -r name url p paths; do
  [ -n "$name" ] || continue
  [ "$want" = "  " ] || case "$want" in *" $name "*) ;; *) continue;; esac
  fetch "$name" "$url" "$(pin "$p")" "$paths"
done > "$DST/MANIFEST.new"
cat "$DST/MANIFEST.new"
# keep the lines of suites not fetched this time
cp "$DST/MANIFEST.new" "$DST/MANIFEST.all"
if [ -f "$DST/MANIFEST" ]; then
  awk 'NR==FNR{s[$1]=1;next} !($1 in s)' "$DST/MANIFEST.new" "$DST/MANIFEST" >>"$DST/MANIFEST.all"
fi
sort -o "$DST/MANIFEST" "$DST/MANIFEST.all"
rm "$DST/MANIFEST.new" "$DST/MANIFEST.all"

if [ -n "$spec" ]; then
  out=work/spec
  stamp="$CXX_DRAFT_TAG $(git -C "$DST/itanium-abi" rev-parse HEAD) $(git hash-object src/scripts/cxx-spec.py src/scripts/itanium-abi.py | tr '\n' ' ')"
  if [ -f "$out/STAMP" ] && [ "$(cat "$out/STAMP")" = "$stamp" ]; then
    echo "spec: $out (current)"
  else
    rm -rf "$out" && mkdir -p "$out"
    python3 src/scripts/cxx-spec.py --tag "$CXX_DRAFT_TAG" --out "$out/cxx-spec"
    python3 src/scripts/itanium-abi.py --out "$out"
    echo "$stamp" > "$out/STAMP"
  fi
  # the parser's tests from the standard's examples (cheap: always rewritten,
  # as src/test/cxx/parse/spec changes)
  "$vtest" --gen parse-examples
  "$vtest" --gen spec-examples
fi

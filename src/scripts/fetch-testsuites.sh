#!/bin/sh
# fetch-testsuites.sh: download the external C compiler test suites into
# work/testsuites/NAME (git-ignored; too large to vendor like gcc-torture).
#
#   src/scripts/fetch-testsuites.sh [NAME...]    # default: all
#
# Each is a shallow (sparse where large) clone at the commit pinned below;
# REV=HEAD fetches the upstream tip instead (then update the pins).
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
# $CXX_DRAFT_TAG) as Markdown by src/scripts/cxx-spec.py, and itanium-abi-*.tsv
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
# there.
set -eu
cd "$(dirname "$0")/../.."

MINGW_REL=20261104
MINGW_NAME=llvm-mingw-$MINGW_REL-ucrt-ubuntu-22.04-x86_64
MINGW_URL=https://github.com/mstorsjo/llvm-mingw/releases/download/$MINGW_REL/$MINGW_NAME.tar.xz
MINGW_SHA256=919380403de87dca3c581c2053230cd298af5e891286628ba0613b7fed370926

RUST_REL=1.49.0
RUST_SHA256=474a0fd0c1da720eb9fa701c73ced702a7599eb265333a18c1b25feeb9566f8e
RUST_CRATES='hashbrown 0.9.0 00d63df3d41950fb462ed38308eea019113ad1508da725bbedcd0fa5a85ef5f7
libc 0.2.79 2448f6066e80e3bfc792e9c98bf705b4b0fc6e8ef5b43e5889aff0eaa9c58743
cfg-if 0.1.10 4785bdd1c96b2a846b2bd7cc02e86b6b3dbf14e7e53446c4f54c92a361040822'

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
  if [ ! -f "$d/$n/rust-src/lib/rustlib/src/rust/library/core/src/lib.rs" ]; then
    fetch_rust "$n.tar.gz" "https://static.rust-lang.org/dist/$n.tar.gz" "$RUST_SHA256"
    rm -rf "$d/$n.tmp" && mkdir "$d/$n.tmp"
    tar -xzf "$d/$n.tar.gz" -C "$d/$n.tmp"
    mv "$d/$n.tmp/$n" "$d/$n" && rmdir "$d/$n.tmp"
  fi
  v="$d/$n/rust-src/lib/rustlib/src/rust/vendor"
  mkdir -p "$v"
  echo "$RUST_CRATES" | while read -r crate version sha; do
    [ -d "$v/$crate" ] && continue
    fetch_rust "$crate-$version.crate" "https://static.crates.io/crates/$crate/$crate-$version.crate" "$sha"
    tar -xzf "$d/$crate-$version.crate" -C "$v"
    mv "$v/$crate-$version" "$v/$crate"
  done
  echo "rust-src $RUST_REL: $d/$n/rust-src"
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
gcc|https://github.com/gcc-mirror/gcc.git|917da9c6e019407c9d469455ad4c50c062470d6c|gcc/testsuite/gcc.c-torture gcc/testsuite/gcc.dg gcc/testsuite/c-c++-common gcc/testsuite/gcc.target/aarch64 gcc/testsuite/lib COPYING3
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
  case "${REV:-}" in HEAD) echo HEAD; return;; esac
  echo "$1"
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
  out=${VCC_SPEC:-work/spec}
  stamp="$CXX_DRAFT_TAG $(git -C "$DST/itanium-abi" rev-parse HEAD) $(git hash-object src/scripts/cxx-spec.py src/scripts/itanium-abi.py | tr '\n' ' ')"
  if [ -f "$out/STAMP" ] && [ "$(cat "$out/STAMP")" = "$stamp" ]; then
    echo "spec: $out (current)"
  else
    rm -rf "$out" && mkdir -p "$out"
    VCC_SPEC=$out python3 src/scripts/cxx-spec.py --tag "$CXX_DRAFT_TAG" --out "$out/cxx-spec"
    VCC_SPEC=$out python3 src/scripts/itanium-abi.py
    echo "$stamp" > "$out/STAMP"
  fi
  # the parser's tests from the standard's examples (cheap: always rewritten,
  # as src/test/cxx/parse/spec-annotations.tsv changes)
  VCC_SPEC=$out "${VTEST:-build/linux/src/vtest}" --gen parse-examples
  VCC_SPEC=$out "${VTEST:-build/linux/src/vtest}" --gen spec-examples
fi

# Bringing a real project up on vcc

The loop that took V8 (2231 TUs) from "34 TUs fail" towards a linked, running
binary, written so the next project (Skia, Chromium parts, ...) reuses it
without a new script.  No one-off helpers: every step below is a command that
is already in the tree or a one-liner.

## 1. Get the drivers

A project's drivers (`run.py`, `bench.py`) are not in the tree
(deleted in e8404362d: the projects are not in the checkout).  Restore them from
history into the worktree, uncommitted:

```
git show e8404362d^:bench/v8/run.py > bench/v8/run.py     # also bench.py, roots.py
git show e031be7e5^:bench/cxx-json.py > bench/cxx-json.py # run.py imports its first_error()
```

Set `VROOM_WORK` to the main checkout's `work/` when running in a worktree.
Build vcc first: `cd src && cmake --preset vcc && cmake --build --preset vcc -j 8`
(`bench/vccbuild.py` is gone).

## 2. Compile every TU, group failures

```
VROOM_WORK=.../work nice python3 bench/v8/run.py -j 8      # ~6 min for V8
```

The summary groups failing TUs by first error and gives `file:line:col` and an
example TU.  `--failing` reruns only the failures, `--force` after a header
change.

## 3. Replay one TU

The command line of a TU comes from the reference build's `ninja -C
work/v8-root/v8/out/clang -t commands d8` (the `-c SRC` line, without `-MD`,
`-MF`, `-o`).  Run `build/linux/src/v++` with those arguments from the build
directory, `-c SRC -o /dev/null`; `run.py`'s `compile_one` is exactly that.
Do not keep a copy of this as a script: import `run.py` and call
`commands()` and `compile_one()`.

## 4. Reduce

Read the line the error names (the first error hides the rest: fix it, run the
TU again).  Write a 10-line test with the same shape and check it with
`v++ -x c++ -std=c++20 -fsyntax-only` and against `clang++` (clang is the
reference).  A reduction goes in `src/test/cxx/` with the other tests of its
clause, not in the scratchpad.

## 5. Fix and verify

- Fix in the clause's file (`sema/CLAUSE/NAME.cpp`); cite `[label]/paragraph`.
- Targeted checks first: the reduction, the clause's tests, then
  `bench/cxx-sema.py --check`, `bench/cxx-spec-refs.py`, `cxx-spec-anchors`,
  `cxx-nullptr` before a PR.
- Rerun `run.py --failing` for the project, then the full run to see nothing
  that compiled broke.

## 6. Build and link with the project's own build

No driver script mixes objects: the project's build links, with `v++` as its compiler
(`CC`, `CXX`, `LD` pointed at it; for V8's GN a `clang_base_path` whose `bin/clang` and `bin/clang++` are symlinks
to `build/linux/src/v++`, the other tools symlinks to the real toolchain's, and `args.gn` as the reference build's:
`enable_rust=false`, no temporal support).  `v++` is clang-compatible: `-c` compiles, an invocation with
inputs and no `-c`/`-S`/`-E` compiles its sources and links with vlink on clang's GNU toolchain line
(`driver/link-linux.cpp`; MinGW: `driver/link-mingw.cpp`); called as `clang++` or `v++` it adds the C++ library
(`-nostdlib++` drops it).  Then `ninja -C out/vcc d8` (a build that is `vbuild`'s: doc/PLAN-build.md).

Undefined symbols at the link are emission bugs (inline static data members, member functions of local or
anonymous-namespace class templates, a function marked undefined by a stale `last_declared`, ...): reduce the
missing symbol the same way (step 4), with `vnm` on the object to confirm what is and is not defined.

## 7. Benchmark

`bench/v8/bench.py` (Octane for V8): each d8 pinned to one CPU, builds interleaved,
median shown; see `RESEARCH-v8-benchmark.md`.  Keep runs short on the shared
machine.

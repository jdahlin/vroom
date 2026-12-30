# WebAssembly as a target: wasm32 and wasm64, C and C++ (steps W0-W12)

Open steps with an issue: [#2123](https://github.com/jdahlin/vroom/issues/2123), [#2203](https://github.com/jdahlin/vroom/issues/2203), [#2204](https://github.com/jdahlin/vroom/issues/2204).

**Goal.** `v++ --target=wasm32-unknown-emscripten` and
`--target=wasm64-unknown-emscripten` compile C and C++ to wasm objects, `vlink`
links them, and the module runs under node with the result the native targets
give.  `-S` is LLVM's wasm text syntax.  Both widths and both languages are in
scope from the start; the order below only decides what is green first.

**Rules.** As for the other targets: clang 23 is the reference
(`clang --target=wasm32|wasm64-unknown-emscripten`), nothing of clang or LLVM
at run time, every function goes through VIR, and what the target cannot
compile yet is an error with the reason, never wrong code.  No step may change
a byte of x86-64 or arm64 output.

**Where the work lands.** Everything is on one branch behind one draft pull
request (the owner's decision), a commit per step or sub-step.  The PR is not
merged until W10's gate holds; if it grows unreviewable, steps W0-W2 (which
stand alone) can be split off as their own PR with the owner's consent.

## History

A first wasm target existed from 2026-11-09 (the old `PLAN-wasm.md`, steps
W0-W9, in git before `1e41041663`): C only, wasm64 first and wasm32 behind it,
a third AST walker of its own (`arch/wasm/codegen/`, 7 960 lines), an
assembler, an object writer, a linker, and Python harnesses that leaned on
emscripten.  It was switched off on 2026-11-13, when every level moved to VIR,
and deleted on 2026-12-08 (`1e41041663`, 21 500 lines).  When it was deleted
it no longer compiled.

| Part (old size) | In this plan |
|---|---|
| Assembler `arch/wasm/as/` (1 640) | Restored and ported (W1) |
| Object writer `platform/wasm/wasm.cpp` (720) | Restored and ported (W1) |
| Linker `ld/wasmld.cpp` (2 600) | Written anew as `platform/wasm/wasm-linker*.cpp`, per-link context (W2), after LLVM's lld ("Where the linker comes from") |
| Driver, predefines, type table, `vasm`/`vlink` hooks (~60 files) | Redone from the removal diff; tables regenerated from clang 23 (W0) |
| Code generator `arch/wasm/codegen/` (7 960) | **Not restored.** It walked the AST; the target is now a VIR lowering (W4-W6) |
| Harnesses `bench/vcc-wasm*.py`, `contrib/wasm`, CI job (~1 700) | Not restored: the tests are vtest suites with a wasm target (W3) |
| `src/port/wasm/`, the explorer, self-build | Out of scope here; W12 names what brings them back |

## Where the linker comes from

`src/platform/wasm/wasm-linker{,-input,-layout,-write}.cpp` and
`wasm-linker-internal.h` follow LLVM's lld (`lld/wasm`, Apache-2.0 with the LLVM
exception; vroom is MIT) in more than behaviour: the steps of a link and their
order, the chunks and symbol kinds, the resolution rules, the functions the
linker writes, the names of many of these and the texts of its messages are
lld's.  The first version was written from knowledge of lld's design and from
what `wasm-ld` was seen to do.  For loadable modules, `-shared`, `-pie` and
shared inputs (`8560dc0120`), lld's sources were open while the code was
written: `Writer.cpp`, `SyntheticSections.cpp`, `Relocations.cpp`,
`InputChunks.cpp`, `OutputSections.cpp`, `Symbols.cpp`, `SymbolTable.cpp`,
`Driver.cpp` and `Options.td`.  No file was copied and the code is not a line by
line translation, but it is not independent of lld either, and nothing in the
tree says so by a notice yet.  The owner has decided
that it is written again (2026-12-28): from `SPEC-wasm-linker.md` and the tests, without lld's
sources or this linker's.

## Measured starting point (2026-12-27)

- `vir::Target` is a bare enum `{None, X8664linux, A64Linux, A64Darwin}`
  (`include/vir/vir.h:374`).  The value that selects a target through the
  driver and both front ends is `pp::Opts::target` (`PpLinuxAarch64`,
  `PpDarwin`, `PpLinuxX8664`, `PpWin64`; `include/frontend/pp/pp.h:124`).
- A target implements one function, `{x64,a64}_vir_function_lower`
  (`codegen/internal.cppm:1685`), chosen in
  `codegen/vir/build-attempt.cpp:510`.  **The target, not shared code, calls
  the register allocator**, so a wasm lowering can leave it out.  The output
  is a per-function chunk of assembly text or binary items; with
  `unit.object_text` the text goes through `as::run` to the object, which
  arm64 with `-g` already does.
- `codegen/` tests the target with `target_is_darwin/X64/WIN64`, about 90
  uses, nearly all binary: **"not x64" means arm64** today.  A third CPU gets
  arm64's ABI choices silently unless each site is audited.
- **VIR's pointer is 64 bits by specification** (`SPEC-vir.md` 213;
  `type_size` has no target argument; the verifier requires pointer loads and
  stores of width 8; `ptradd`, `psub`, `p2i`, `i2p` are i64).  Both builders
  write 8 as a literal (C walker: `op_bin(.., 8, ..)`; C++:
  `slot(8, 8)` in `vir-build/function.cpp`).  Nothing in the tree is ILP32;
  Windows' LLP64 is the only variation.
- The C front end's types are one LP64 table (`frontend/cplusplus/c/type.cpp:12`)
  patched per target (`translation-unit.cpp:130`); `CC_PTRSIZE(c)` is the
  constant 8 but already takes the context.  The C++ front end is better
  prepared: `ImplementationDefinedBehavior` carries `pointer_width` and
  `long_width` (`include/frontend/cplusplus/cplusplus.h:151`).
- vtest has one `Host` (`bin/vtest/host.cpp`), with arm64 as the only second
  target (`VTEST_QEMU=1`); "`expect_arch` is set" means arm64 in several
  places.  Per-target files exist: `NAME.<arch>.expect`, `skip-<arch>.tsv`
  (verbs `skip`, `xfail`, `unlist`), `NAME.<arch>.symbols`; directives
  `vcc-requires: cpu= os=`, `cxx-run-requires: cpu=|os!=`, `cxx-run-xfail`.
- Tools on the development machine: clang, wasm-ld and compiler-rt 23.1.8
  for wasm32 and wasm64; node 22, which has no memory64 (node 24 and later
  run it without a flag).
- clang 23 for `wasm32-unknown-emscripten`: ILP32, `long` and `size_t` 4
  bytes (`size_t` is `unsigned long`), `char` signed, `long double`
  binary128, `wchar_t` `int`, `va_list` `void *`.  With `-fwasm-exceptions`
  it emits the legacy `try`/`catch` instructions, the tag `__cpp_exception`
  (`i32`, `i64` on wasm64) and `_Unwind_CallPersonality`.

## The data model

| | x86-64 Linux | wasm64-emscripten | wasm32-emscripten |
|---|---|---|---|
| pointer, `long`, `size_t` | 8 | 8 | **4** |
| `long double` | x87 | binary128 | binary128 |
| `char` | signed | signed | signed |
| `va_list` | struct | `void *` | `void *` |
| `wchar_t` | `int` | `int` | `int` |
| largest alignment | 16 | 16 | 16 |
| member function pointer, guard variable | Itanium | ARM's variant | ARM's variant |
| constructors and destructors | return void | **return `this`** | **return `this`** |

wasm64 is LP64, so it needs no change to pointer width anywhere; that is why
it goes first.  The other triples clang accepts (`wasm32-wasip1`,
`wasm32|wasm64-unknown-unknown`) differ only in predefines and the C library;
they are accepted when W0's tables have them and are not test targets.

## Design

### Target identity (W0)

`PpWasm32` and `PpWasm64` in `pp::Opts::target` (the MSVC pseudo-target's
number 4 in `predef.cpp:26` moves out of the way), `vir::Target::Wasm32` and
`Wasm64`, `obj::EmWasm32/64` with `ObjWasm`.  In `codegen/` the binary
predicates become a three-way `CODEGEN_CPU(c)` where the answer differs per
CPU; the audit of the ~90 sites is part of W0 and is logged in this file
(site, what arm64 and x86-64 choose, what wasm needs).  A site not yet
audited fails for wasm with an internal error rather than taking arm64's
branch.

### Pointer width in VIR (W7): decision needed, recommendation below

- **A. The pointer's width is the unit's.** `Type::Ptr` is 4 bytes when the
  function's target is `Wasm32`; the offset operand of `ptradd` and the
  results of `psub`/`p2i` are the *index type*, i32 there.  `type_size`
  takes the target; the verifier, the interpreter, the printer/parser and
  the passes that treat `Ptr` and `I64` alike (`slot-forwarding`,
  `tail-recursion`, `aggregate-copy`) ask for the index type.  The builders'
  literal 8s become `pointer_bytes()`.
- **B. VIR keeps 64-bit pointers; wasm32 truncates in the lowering.** Fewer
  files change, but a pointer in memory is still 4 bytes (so the verifier and
  builders change anyway), and every comparison, `p2i` and difference needs a
  canonical upper half, or `p + (size_t)-1` compares wrong.

**Recommended: A.**  B's saving is small once memory widths are counted, and
its failure mode is a silent miscompile.  A is validated by x86-64 and arm64
staying byte-identical and by `vir-roundtrip`/`vir-equiv` running at both
widths.

### The lowering (W4-W6): `arch/wasm/vir/`

VIR in, LLVM-syntax wasm text out, per function; `unit.object_text` sends it
through the assembler for `-c` (a direct encoder is W11).  The same cut of
files as the other lowerings where the topic exists.

- **Values.** No register allocator.  A VIR value is a wasm local; a value
  with one use, defined in the same block with nothing between that could
  observe the order, stays on the operand stack (the usual stackification).
  Block parameters are locals assigned on the edge.  Locals of one type whose
  live ranges do not overlap share an index (liveness is already computed for
  the allocator).
- **Control flow.** VIR's CFG to `block`/`loop`/`br`/`br_if`/`br_table`
  through the dominator tree (`vir_dominators_build`), by the algorithm of
  LLVM's `WebAssemblyCFGStackify` (block order first, then scope placement).
  Irreducible flow gets a dispatch loop on a label local, as
  `FixIrreducibleControlFlow`; computed `goto` is refused, as clang refuses
  it.  This is the part the old generator did not have and the largest
  single piece.
- **Memory.** Slots that survive promotion live in a frame on the shadow
  stack (`__stack_pointer`, grown down, 16-byte aligned), as clang's.
  `alloca` and VLAs move the same global.
- **Calls.** clang's `WebAssemblyABIInfo`: scalars as wasm values, a record
  with one scalar member as that scalar, other aggregates by pointer to a
  copy, aggregate returns through a hidden first parameter, variadic
  arguments in a buffer on the caller's frame.  `call_indirect` needs the
  callee's wasm signature, so every VIR call carries one (`.functype`).  A
  call through a mismatched prototype traps in wasm where it works natively;
  those tests are marked, not worked around.
- **Wide and soft types.** `__int128` as two i64 in memory with library calls
  for `*`, `/`, `%` and shifts; binary128 `long double` through the
  soft-float calls.  The helpers are vcc's own (`runtime/`, built for wasm by
  vcc: the W8 runtime), not compiler-rt.
- **Vectors.** VIR's 128-bit vectors map to `v128` only under `-msimd128`
  (clang's default for these triples is without it); without it the
  vectorizer is off for the target and a vector value is refused with the
  reason until the scalar expansion exists.
- **Atomics and TLS.** Without `-pthread` there is one thread: atomic
  operations are plain ones and `thread_local` is a plain object, as clang
  does.  `-pthread` (shared memory, `-matomics`) is W14.
- **Target passes.** Rows of the pass table for wasm alone
  (`VirbuildPassFlagTargetWasm`), as x86-64 has; the first is turning
  `select`-shaped diamonds into `select`.
- **Inline asm.** An operand is the number of a local, as clang's
  (`inline-assembly.cpp`).

### C++ (W9)

- Predefines and `__has_*`: wasm32 and wasm64 rows in
  `src/tools/gen-cxxpredef.py`'s `TARGETS`, regenerated with clang++ 23.
- ABI: Itanium with clang's `WebAssemblyCXXABI`: member function pointers and
  guard variables as ARM's, constructors and destructors return `this`,
  `__cxa_atexit` for static destructors.  Mangling is unchanged.  Every
  difference is one predicate on the target, cited as `[abi:...]` or
  `[ext:wasm-cxxabi]`.
- Exceptions: wasm exception handling as clang's `-fwasm-exceptions`
  (legacy `try`/`catch`, which clang 23 still emits by default, the tag
  `__cpp_exception`, `_Unwind_CallPersonality`, the landing-pad context and
  an LSDA in `.gcc_except_table`).  VIR's `invoke`/`landingpad`/`resume` are
  enough; the scope placement of W5 gains `try` scopes.  `PLAN-vir-eh.md`
  gets a step for it.
- `setjmp`/`longjmp` (C too) is the same mechanism (`__wasm_setjmp`,
  `__wasm_longjmp`, the tag `__c_longjmp`) and comes with it.

### Runtime and running tests (W3, W8)

A test needs a C library, start-up code and, for C++, libc++ with exception
support, **for both widths**.  wasi-libc has no wasm64 and no exceptions;
emscripten's sysroot has all of it, which is also why the triples are
emscripten's.

- `src/scripts/fetch-testsuites.sh emscripten` fetches a pinned emsdk
  release (SHA-256 checked, like `llvm-mingw`) into `work/emscripten` and
  builds its system libraries once for both widths in standalone mode (no
  JavaScript glue: the module imports WASI's `fd_write`, `proc_exit` and a
  few more).  `fetch-testsuites.sh node` fetches a pinned node 24 or later.
  CI's image gets both.
- vtest links in process with `vlink` (W2) against that sysroot and runs the
  modules **in shards, many modules per node process**, through a launcher
  that vtest writes (imports, stdin, arguments, exit status, a timeout per
  case); no process per test.
- `libvccrt` for wasm (W8) replaces compiler-rt's builtins, built by vcc.
- Open: whether emscripten's standalone mode covers wasm64 for all of what
  the suites call.  W3 settles it first; the fallback is emscripten's own
  JavaScript runtime as the launcher.

### Tests: every suite, filtered with the existing markers

`vtest suite NAME --target wasm32|wasm64` (a command-line option; no new
environment variable) for every suite that builds and runs programs: `vcc`,
`gcc`, `tcc`, `inline`, `alias`, `abi`, `cxx-abi`, `eh`, `bitint`, `atomic`,
`cxx-run`, `gcc-dg`, `gcc-execute`.  The aim is that all tests run; a test
that needs what the target lacks is filtered with what exists:

- a property of the test: `vcc-requires: cpu=`/`os=`, `cxx-run-requires:
  cpu=`/`os!=` in the source (inline asm for one CPU, `fork`, signals,
  `mmap`, native TLS models);
- a known bug: `vcc-xfail`/`cxx-run-xfail` or an `xfail` line in
  `skip-wasm32.tsv`/`skip-wasm64.tsv` with its issue, so the fix is an
  XPASS error;
- a different right answer: `NAME.wasm32.expect`, `NAME.wasm64.expect`
  (`sizeof(long)` printed, layouts) and `.symbols` twins.

What changes in vtest is only that "`expect_arch` is set" stops meaning
arm64 and that `skip-<arch>.tsv` is read for the wasm names; no new marker
kind.  ABI suites compare against clang's recorded output, taken once and
checked in, as today.  The compile-only and shape suites (`asm-shape`,
`vir-shape`, `pic`, `debug-info`) get wasm cases when the step that produces
the output lands.

## Steps

Each step is done when its criterion holds **and** x86-64 and arm64 are
unchanged (the C and C++ suites at `-O0`..`-O3`, `ctest --preset vcc`).

| # | Deliverable | Criterion |
|---|---|---|
| W0 | **Target identity and front ends, wasm64.** The triples, `PpWasm32/64`, `vir::Target`, predefines and `__has_*` for C and C++ from clang 23, the C type table and `va_list`, `ImplementationDefinedBehavior`, the `codegen/` predicate audit | `v++ -dM -E` = clang's for both triples, C and C++; `-fsyntax-only` layout claims checked by clang for wasm64; `-c` fails with "no code generator for wasm yet" |
| W1 | **Assembler and object writer.** `arch/wasm/as/`, `platform/wasm/wasm.cpp` restored; `vasm --target=wasm32|wasm64` | `vtest vas-obj-wasm`: `src/test/vas-obj/wasm32-*.s`, `wasm64-*.s` objects = clang's (hashes checked in); a source clang refuses is refused |
| W2 | **Linker.** `platform/wasm/wasm-linker*.cpp` in `vlink` (`-m wasm32|wasm64`, wasm-ld's command line) | `vtest vlink-wasm`: clang's objects linked, what a loader sees of the module against wasm-ld 24's recorded answers; its `bad-*` corrupt objects and archives fail cleanly, under ASan too |
| W3 | **vtest target and runtime.** `--target wasm32|wasm64`, the sysroot fetch, the node launcher, shard running; clang-built objects stand in for vcc's | A clang-compiled hello and one test of each suite link with `vlink` and run under node at both widths; standalone-mode question answered |
| W4 | **Lowering, straight-line and structured, wasm64, `-O0`.** Values and locals, integer and float operators, loads and stores, the frame, direct and indirect calls with clang's ABI, reducible control flow, data objects | `vtest suite vcc --target wasm64 -O 0`: every test passes or carries a marker with a reason |
| W5 | **All of C's control flow and types, wasm64.** Irreducible flow, `br_table`, varargs, bit-fields, VLAs and `alloca`, `__int128` and `long double` through calls | `gcc`, `tcc`, `inline`, `alias`, `bitint`, `abi` suites, wasm64, `-O0` |
| W6 | **Optimization levels.** `-O1`..`-O3` (the shared passes; stackification and local sharing; wasm's pass rows) | The W5 suites at every level; `vir-equiv` with wasm64 as the unit's target |
| W7 | **wasm32.** Pointer width in VIR (decision above), ILP32 in the C front end and both builders, 32-bit relocations and data directives | Everything of W4-W6 with `--target wasm32`; `vir`, `vir-roundtrip` at both widths; layout claims for wasm32 checked by clang |
| W8 | **`libvccrt` for wasm.** The `__int128`, binary128 and complex helpers built by vcc for both widths | The suites link without compiler-rt's builtins |
| W9 | **C++.** Predefines, the ABI differences, static initialization, RTTI, exceptions and `setjmp` | `cxx-run`, `cxx-abi`, `eh` at both widths, `-O0`..`-O3`; `cxx-mangle-unit` for the targets |
| W10 | **CI.** A `wasm` job (`wasm.yml` reused by `premerge.yml`), the image with node and the sysroot, `src/ci-tests.cmake` entries with label `wasm`, preset `wasm` | The job is green and required; the draft PR becomes ready for review |
| W11 | **Direct objects and debug info.** Binary items instead of text for `-c`; DWARF in custom sections (`PLAN-debuginfo.md`) | Objects byte-identical to the text path's; `dwarf` suite cases for wasm |
| W12 | **SIMD** (the owner's goal): `-msimd128`, 128-bit vectors as `v128`, `<wasm_simd128.h>`, the vectorizer | The vector tests of `vcc` and `cxx-run` with and without `-msimd128`, same output; intrinsics against clang's |
| W13 | **Control flow and size.** Loops as `loop`, values on the operand stack, `br_table` | Module size and run time measured against clang's on the suites and SQLite |
| W14 | **Threads** (the owner's goal): `-pthread`, atomic instructions, thread-local storage | `atomic`, `cxx/thread` and a pthreads program under node |
| W15 | **Large projects** (the owner's goal): SQLite, FFmpeg, Python and Skia built through vcpkg for wasm32 | Their ports' own tests under node |
| W16 | **Later, not in this PR.** WASI triples as test targets, vcc built for wasm and the explorer (`src/port/wasm`, `contrib/wasm` from history) | Each gets its own plan entry when it starts |

W1 and W2 depend on nothing in W0 beyond the enum values and can go first or
in parallel; W3 needs W2; W4 needs W0 and W1.  W7 is independent of W8 and
can move before W5 if wasm32 results are wanted early: the pointer-width
change is cheaper while the lowering is small.

## Size and risk

| Step | New or changed lines (estimate) | Main risk |
|---|---|---|
| W0 | 1 500 + generated tables | the binary target predicates in `codegen/` |
| W1-W2 | 5 000 restored, ~1 000 changed | a month of renames and the `ld` context split |
| W3 | 1 200 | emscripten standalone on wasm64; node version |
| W4-W6 | 4 000-5 000 | structured control flow from an arbitrary CFG |
| W7 | 1 500 across VIR, both builders, the C front end | every literal 8; passes that equate `Ptr` and `I64` |
| W9 | 2 000 | `try` scopes in the stackifier; libc++abi's wasm personality |

The existing lowerings are 6 700 lines (x86-64) and 5 000 (arm64); wasm has
no allocator interplay, no addressing-mode folds and no frame layout beyond
one pointer, and has the scope placement instead.

## Decisions

What clang 23 does by default, where it does something:

1. **Pointer width in VIR**: a pointer is 64 bits in VIR on both targets, and
   the lowering narrows it where wasm32 takes an address (B of W7): no pass
   had to change.
2. **Sysroot**: emscripten's for both widths, the only one with wasm64 and
   exceptions; fetched and pinned for the tests, no build dependency of the
   compiler.
3. **Exceptions**: the legacy `try`/`catch`, clang's default and what the
   sysroot's libc++abi is built for.  `try_table` is not made.
4. **One PR**: all steps in #1732.

What the targets do not have is an error: exceptions and `longjmp` through
JavaScript, `_Float16`, and, as a name nothing declares,
`__builtin_wasm_rethrow`.  Without `-fwasm-exceptions` a handler is left
out and a `throw` calls the library, as with clang.

## Status

- 2026-12-27: plan written.  clang 23.1.8, wasm-ld and compiler-rt for both
  widths installed on the development machine; the tree builds and nothing
  of wasm exists in it beyond the "unsupported target" errors
  (`command/target-triple.cpp`, `bin/vasm/vasm.cpp:212`).  No step started.
- 2026-12-27, **W3: done except for vlink** (it links with `--linker
  wasm-ld` until W2's `-m wasm32|wasm64`).
  - **Runtime decided: emscripten's standalone mode covers both widths**;
    the fallback (emscripten's JavaScript runtime) is not needed.  Pins:
    emscripten 6.0.5 and node v26.15.1 (`fetch-testsuites.sh emscripten
    node`; 294 MB download, 1.5 GB unpacked, 73 MB after
    `emscripten-prune`; node 233 MB).  6.0.5 is the last release whose
    libunwind has `_Unwind_CallPersonality`, which clang 23 calls from a
    landing pad; 6.0.6 and later (LLVM 24) call `__gxx_wasm_personality_v0`
    directly, so the pin moves with the reference clang.  Node 22 has no
    memory64; 26 does.
  - **Compile**: `--target=wasmNN-unknown-emscripten -fwasm-exceptions`
    (legacy `try`/`catch`, and `setjmp`/`longjmp` on the same mechanism;
    clang needs `-mllvm -wasm-enable-sjlj` for the latter), `-pthread` for
    threads.  **Link** (wasm-ld's line, `bin/vtest/wasm-target.cpp`):
    `-m wasmNN --stack-first -z stack-size=8388608 --max-memory=2147483648
    --initial-heap=16777216 crt1.o OBJECTS [libc++abi-legacyexcept]
    libunwind-legacyexcept libstandalonewasm-memgrow-pure
    libprintf_long_double libc libdlmalloc libstubs
    libclang_rt.builtins-legacysjlj libc`; with threads the `-mt` variants,
    `crtbegin-mt.o`, `--import-memory --shared-memory --export-table`, five
    exports and `--allow-undefined-file=src/test/rt/wasm-thread-imports.txt`.
  - **What generated code must name**: `__main_argc_argv` (or
    `__main_void`), `__stack_pointer`, `__indirect_function_table`; for
    `setjmp` `__wasm_setjmp`, `__wasm_setjmp_test`, `__wasm_longjmp` and the
    tag `__c_longjmp`; for exceptions the tag `__cpp_exception`,
    `_Unwind_CallPersonality`, the thread-local `__wasm_lpad_context` and
    libc++abi's `__cxa_*`.  A function given to `__cxa_atexit` must have the
    type `(pointer) -> void`: a destructor returns `this` on wasm, and clang
    23 registers the destructor itself for a lifetime-extended static
    temporary, which traps at exit (7 `cxx-run` tests).
  - **vtest**: `--target wasm32|wasm64` and `--linker PROG`; a shard's
    modules run in one node process (`src/test/rt/wasm-run.mjs`: WASI
    imports, stdin, arguments, a time limit per case, threads as workers,
    traps as signals).  `vtest wasm-runtime` (ctest label `wasm`) tests
    sysroot, link line and launcher on objects clang compiled: 20 of 20.
    There are no `skip-<arch>.tsv` tables in the tree any more: the tests
    say it themselves (`skip when=os:emscripten`, `skip when=arch:wasm32`,
    `NAME.wasm32.expect`), as the section above should now be read.
  - **clang 23 + wasm-ld standing in for vcc** (`-O2`, before the markers
    were added; passed of collected, wasm64 / wasm32): vcc 533/573, 486/569;
    gcc 1607/1692, 1608/1692; tcc 101/111, 103/111; inline 83/107, 83/107;
    alias 45/45, 45/45; abi 34/41, 32/40; cxx-abi 22/28, 19/28; eh 36/42,
    34/42; atomic 4/4, 3/4; cxx-run 4260/4375, 4172/4373; bitint 12/73,
    12/73.  No failure is the runtime's.  What is left is the reference
    compiler's: GCC extensions clang lacks (already `xfail` in the tests),
    no `_BitInt` above 128 bits, `_Float16`, `__bf16` or `__builtin_longjmp`
    for wasm in clang, no tail calls without `-mtail-call`, clang crashes
    on `cleanup` with `-fexceptions` in C (5 `eh` tests) and on three
    floating-point tests, x86-64's expected output where a test has no
    answer for another CPU.  These are decisions for W4-W9, not marked.
  - Standalone mode has no file system, processes, signals or `mmap`; a
    trap is reported as signal 4, a stack overflow or bad access as 11.
    A cleanup between `setjmp` and `longjmp` in one frame runs at the
    `longjmp` (wasm's `longjmp` is an exception): `setjmp-invoke-dtor`
    prints 2 with clang.
- 2026-12-27, **W1: done.**  `arch/wasm/as/` and `platform/wasm/wasm.cpp`
  write what LLVM MC writes, for both widths and for the emscripten and
  `unknown` triples; `vasm --target=wasm32-...|wasm64-...`, and
  `wasm::assemble_with` for the code generator.
  - **Measured**: 11,088 of 11,088 objects byte-identical to `clang -c`
    (clang 23.1.8's `-S` output of `test/vcc`, gcc-torture, `cxx-run` and
    others in 21 variants: both widths, `-O0`/`-O2`/`-O3 -msimd128`, `-g`,
    `-pthread`, both exception models, the `unknown` triple).  ASan+UBSan
    over 2,400 corrupted sources: no report, exit 0 or 1 (one finding fixed,
    an empty name in the line table).
  - **Beyond MC**: `.set NAME, CONSTANT` and `NAME = CONSTANT` fold into
    data directives and constant operands (llvm-mc refuses them), a
    `.functype` may be repeated, and there is no type checker: an
    instruction's feature and stack are not verified (clang needs
    `-Wa,--no-type-check` and the `-m` feature flags for some of the test
    sources; their first line says which).
  - **Tests**: `vtest vas-obj-wasm`, 17 sources, < 0.05 s.
- 2026-12-27, **W2: done.**  `platform/wasm/wasm-linker*.cpp` behind
  `ld::ld_main` (`ld::wasm_link`, `ld::wasm_link_wanted`,
  `ld::wasm_ld_main`): chosen by the name `wasm-ld`, `-m wasm32|wasm64` or a
  WebAssembly first input.  As wasm-ld, wasm64 objects need `-m wasm64`.
  So `--linker wasm-ld` in W3's line can go.
  - **Has**: lazy archives, `--whole-archive`, `-L`/`-l`, comdat, weak and
    weak-undefined stubs, `--gc-sections`, string merging (`-O1` and up),
    `--no-entry`, `-e`, `-u`, the `--export*` family, `--allow-undefined`
    and `--allow-undefined-file`, `--import-undefined`,
    `--unresolved-symbols`, emscripten's stub libraries, `-z stack-size`,
    `--stack-first`, `--global-base`, the memory and table options,
    `--shared-memory` with passive segments and `__wasm_init_memory`, TLS
    (`__wasm_init_tls`, `__tls_base`/`__tls_size`/`__tls_align`, GOT
    globals), init functions by priority, tags, every relocation type,
    DWARF sections with tombstones, `--strip-all`/`--strip-debug`, the
    name, producers and target_features sections, `--features` and the
    feature checks, wasm-ld's messages and its limit of 20.
  - **Measured against LLD 24** (emscripten 6.0.5's wasm-ld, the one W3
    links with; byte for byte): 86 of 86 option sets (43 at each width)
    the same module or the same errors; each of the 11,088 objects of W1's
    corpus alone with `--no-entry --allow-undefined --export-all`: 10,516
    identical modules, 572 the same error (`-g` objects naming
    `__stack_pointer`), 0 differences; emcc's own link lines replayed
    through vlink for a C hello, a C++ program with iostream, containers,
    `thread_local` and a global constructor (`-O0`, `-O2`, `-Oz`, `-g`,
    `-fexceptions`, `-fwasm-exceptions`, `-sMEMORY64`, `-sSTANDALONE_WASM`,
    custom memory, stack and global base, an export list) and a pthreads
    program at both widths: identical modules, right output under node 26.
    ASan+UBSan over 2,100 corrupted objects and archives: no report, no
    hang.
  - **Not there**: `-r`, LTO bitcode inputs ("unknown file type"),
    thin archives, thread-local data initialized with the address of a
    symbol reached through the GOT (an error).  A function signature
    mismatch is a warning; wasm-ld also makes a trapping stub.  The name
    section's demangled names are `common/itanium-demangle.h`'s: where it
    cannot demangle a name LLVM can (13 names of libc++ in the iostream
    program) the section differs from wasm-ld's; with `--no-demangle` it
    does not.  `-Map`, `--emit-relocs`, `--compress-relocations`, `--wrap`
    and thread-count options are accepted and ignored.  Features in error
    messages come in a different order than wasm-ld's hash table gives.
  - **Tests**: `vtest vlink-wasm`, 55 links and 22 corrupt inputs, < 0.05 s.
- 2026-12-27, **W4, W5, W6, W7, W9: every suite green, both widths.**  The
  lowering is `arch/wasm/vir/`; pointers are 64 bits in VIR with a load and
  store width of 4 on wasm32 (B above, with the widths of A).
  - **Measured** (`vtest NAME --target wasm32|wasm64`, linked by `vlink`,
    wasm32 / wasm64, failures 0 unless named): `cxx-run` 4268 / 4323, `gcc`
    1626 / 1626, `tcc` 106 / 105, `vcc` 534 / 550, `alias` 45 / 45, `abi`
    36 / 38, `cxx-mangle-unit` 103 / 103, at `-O0` to `-O3`.  What does not
    run is marked in the test with its reason.
  - Beyond the steps: tail calls (`-mtail-call`: `musttail`, a coroutine's
    transfer, sibling calls), `-fstack-protector*`, inline assembly, DWARF
    (`-g`: line table, types, globals and, at `-O0`, locals).
- 2026-12-27, **W13: done but for measuring large programs.**  Structured
  control flow (`control-flow.cpp`: the dominator tree, a dispatch only for
  loops with two entries, computed gotos and `setjmp`), dense switches as
  `br_table`, expression trees on the operand stack and wasm32's pointers
  in `i32` locals (`expression.cpp`).  The `vcc` suite at `-O2` runs in
  10 s instead of 140 s (V8's optimizer on the old dispatch loops).
  `eh`, `cxx-abi`, `atomic`, `inline` and `bitint` are green too, `-O0` to
  `-O3`, both widths.  A computed goto still makes its whole function a
  dispatch; a `ptradd` with a constant is folded into an access only from a
  pointer the program holds as such.
- 2026-12-27, **W14: works.**  `-pthread`: a thread-local is
  `__tls_base` + `x@TLSREL`, the landing pads' context too; atomics,
  mutexes, `<thread>` and thread-local destructors run under node with
  shared memory (`vtest wasm-runtime` compiles its programs with threads
  with `v++`).  Add, subtract,
  exchange, and, or and xor are `atomic.rmw` instructions, as in clang; min,
  max and nand are loops, for which WebAssembly has none.
- 2026-12-27, **W12: the builtins work.**  Clang's `__builtin_wasm_*` in C
  and C++, `-msimd128`, and `<wasm_simd128.h>` through emcc.  The
  vectorizer uses them.  Of the other builtins `__builtin_wasm_rethrow` is
  missing, which none of the projects above nor emscripten's libraries say.
- 2026-12-28, **W12: the vector operators are instructions**, in C as in
  C++: `WasmLaneOperations` for both walkers, whole-register copies,
  `lane-moves` and `vector-constants` for WebAssembly too, and a pass of its
  own, `wasm-operators` (`arch/wasm/vir/operators.cpp`).  The 246 functions
  of `<wasm_simd128.h>`, each alone at `-O2`: 719 instructions in C and 715
  in C++, where clang 23 has 680 and we had 5,523 and 6,210; their results
  are clang's at `-O0` to `-O3`.  `vcc/wasm-vector-operators.c` (and as C++)
  passes `-msimd128` in CI.  Left: loads that widen or fill
  (`i16x8.load8x8_s`, `v128.load32_zero`) are two or more instructions, and
  `v++` calls `memset` where C++ says `__builtin_memset`.
- 2026-12-27, **W10: done**: the job `debian13-clang23-wasm` of `x86.yml`,
  preset `wasm`.
- 2026-12-27, **W15: started.**  emcc 6.0.5 with `v++` as its clang and
  `vlink` as its `wasm-ld` builds its own system libraries (musl,
  compiler-rt, libc++, libc++abi, libunwind, dlmalloc) at both widths, and
  a C program, one with iostreams, containers, `thread_local` and
  exceptions, and one with pthreads run under node at `-O0` and `-O2`.
  Tried by hand.  Exceptions and `longjmp` through
  JavaScript (emcc's default without `-fwasm-exceptions` and
  `-sSUPPORT_LONGJMP=wasm`) are refused.
- 2026-12-27, **W15: SQLite.**  `packages/triplets/wasm{32,64}-emscripten-vcc.cmake`:
  sqlite3, zlib, liblzma, libpng and lzo install, their smoke programs run
  under node, and the port `sqlite3-tests` runs SQLite's `fuzzcheck` (46,391
  cases, 0 errors, both widths).  `vtest --tests --preset packages -R
  emscripten` runs all 28 tests; they need `work/emscripten` and vcpkg, so CI
  does not.
- 2026-12-27, **W15: CPython 3.14 and FFmpeg 9.1, by hand; no port yet.**
  CPython for wasm32 runs under node with sqlite3, zlib and lzma, and the 16
  of its test files tried pass but `test_call`, which wants a module of the
  test build.  `Python/emscripten_syscalls.c` was compiled by clang: it needs
  `__externref_t`, which `v++` has not.  FFmpeg with threads and `-msimd128`:
  2,320 of FATE's 3,059 tests started and none failed, then stopped.  `v++`
  links a module itself (`vroom/toolchain-wasm.cpp`), and has `-mgc`'s
  `__builtin_wasm_test_function_pointer_signature` in C, not in C++.
  Left then: the two ports, `__externref_t`, `vlink -shared` (loadable modules).
- 2026-12-27, **W15: Skia for wasm32.**  `packages/ports/skia` takes the
  Emscripten triplet: Skia's own toolchain with `v++` and `vlink` behind emcc,
  simd128, threads, FreeType.  `dm` runs under node: 2,204 unit tests and
  1,064 drawings pass.  It found C++ passing a record of one int as an i64
  (`doc/CODEGEN-miscompiles.md`), the type of a function that is only
  addressed, arrays of 16 bytes without clang's alignment, and `vlink` making
  an invalid module of a call with another type.  wasm64 is not there: Skia's
  build has none.
- 2026-12-27, **W13: size and speed, Skia's `dm` against clang 23's** (both by
  emcc at -O3 with simd128): the 983 drawings are the same bytes.  27.4 MB
  against 19.2; `dm --src gm` takes 38 CPU seconds against 30 (43 before small
  copies became loads and stores).  Most of the size is VIR's inliner, which
  is generous on every target: a JSON writer's calls make one object 684 KB
  against 106.  The limits are `codegen/vir/build-attempt.cpp`'s, no
  business of this target.
- 2026-12-28, **W11: the debug information is tested.**  `debug-info` has both
  targets (signatures, types and inlined calls, `llvm-dwarfdump --verify`) and
  `dwarf` that `-g` does not change the code, which it did: a `.loc` between
  two instructions kept them from being combined.  The rows are now beside the
  body (`locals.cpp`), inlined calls have their entries, and a value computed
  where it is read has a row of its own.  Left of W11: direct objects.
- 2026-12-28, **W13: size, in the lowering.**  Locals are numbered once the
  body is written, only those read, a type's in a row (`locals.cpp`);
  conditions, comparisons and narrowings are combined with their operands
  (`peephole.cpp`); an access adds a constant of up to 1024 itself; on wasm32 a
  number that fits 32 bits has an i32 local; a branch to a block that only
  returns is a return.  SQLite at `-O2` for wasm32: 1,710,693 bytes of code
  before, 1,462,780 now, clang 23 1,082,143; after `wasm-opt -O2` 1,328,549,
  1,181,210 and 961,866.
  Skia's `dm` is 27.0 MB (27.4).  SQLite, CPython, FFmpeg and Skia were built
  again from source for wasm32 after it, and their tests pass.  Left: block arguments copied between locals that
  could be one, counters of 64 bits over 32-bit addresses, and the inliner
  above.
- 2026-12-27, **W15: `packages/ports/ffmpeg-tests`** builds FFmpeg 9.1 with
  threads and simd128 and runs FATE's tests that need no samples, but the
  groups of one per pixel and sample format: 687 tests, in node.  Three are
  left out that are no compiler's: `random_seed` and `sws-unscaled-threaded`
  do not end with clang 23 either, `parseutils` sets a time zone.
- 2026-12-27, **`__externref_t` in C**, with `__builtin_wasm_ref_null_extern`
  and `__builtin_wasm_ref_is_null_extern`: VIR's type `externref`, whose slots
  are locals.  In C++ since 2026-12-28.  No table of them, no global.
- 2026-12-27, **W15: `packages/ports/cpython-tests`** builds CPython 3.14.11,
  every file by `v++`, with sqlite3, zlib and lzma, and 17 of its test files
  pass in node (3,111 tests, 162 of them skipped by CPython itself).  Left
  of W15: `vlink -shared`, for loadable modules, which `test_call` and
  `test_capi` want.
- 2026-12-27, **W15: loadable modules.**  `v++ -fPIC` addresses a symbol from
  `__memory_base` and `__table_base` or through `GOT.mem` and `GOT.func`, and
  `vlink` makes modules (`-shared`, `-pie`, a main module by
  `--unresolved-symbols=import-dynamic`) and takes them as inputs
  (`-Bdynamic`, `-l`, `-rpath`): of 1,728 links compared with wasm-ld 24, both
  widths, with threads and `extended-const`, each gives the same bytes or fails
  alike (24 name another of two errors).  emcc's
  `MAIN_MODULE`/`SIDE_MODULE` programs run in node with `dlopen` and with a
  module named at link time (virtual calls, exceptions, function pointers and
  data across the two), -O0 to -O3, wasm32 and wasm64.  Definitions are hidden
  by default now, as clang's driver has it, and the assembler has `.incbin`
  and `.dc`.  `packages/ports/cpython-tests` is built with them now
  (`--enable-wasm-dynamic-linking`, six test modules loaded): 21 test files,
  `test_call`, `test_capi`, `test_import` and `test_importlib` among them,
  5,933 tests, 498 of them skipped by CPython itself.

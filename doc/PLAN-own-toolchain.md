# No GCC and no clang on the machine

Open steps with an issue: [#2064](https://github.com/jdahlin/vroom/issues/2064), [#2117](https://github.com/jdahlin/vroom/issues/2117), [#2118](https://github.com/jdahlin/vroom/issues/2118).

Status (2026-12-29): OT0 is done for x86-64 (`vtest own-toolchain`); the others are open.

A program built by vroom should need nothing of an installed GCC or clang.  The compiler's
headers, the startup objects, libgcc's helpers and the unwinder become our own, written from
their specifications.

**Stays external for now** (the owner, 2026-12-29): libc, with its own `crt1.o`, `crti.o` and
`crtn.o`, and libc++ with libc++abi.  libstdc++ comes with GCC: where it is installed it keeps
working, and on a machine without it a C++ program uses libc++.

**Done when** v++ builds and runs the C and C++ run suites on x86-64 and arm64 Linux in a system
that has libc and libc++ and no file of GCC, clang, compiler-rt or LLVM's libunwind.

## How it is written

1. **From the specification.**  Each file names the documents it was written from, and cites the
   section where a rule is not obvious.  Where a document leaves a choice open, a small program
   asks what GCC or clang does, and the comment records the answer.
2. **Not from their source.**  libgcc, compiler-rt, libunwind and the two compilers' headers are
   not opened for this work, and no text of theirs comes into the tree.  Names, signatures and
   observed results are the interface, and may be used.
3. **By demand, one whole family at a time.**  A program, a test or our own code generator has to
   need something of a family before it is written.  Then the family is finished, so that the
   next program does not meet its other half.
4. **Missing is an error.**  A header lacks an intrinsic we have not written, and a link names the
   helper it did not find.  Nothing falls back in silence to a GCC that happens to be there.
5. **Tests run no other compiler.**  Expected results are recorded once and checked in
   ([PLAN-no-clang-in-tests.md](PLAN-no-clang-in-tests.md)).

| Part | Specification |
|---|---|
| Language headers | The C standard's freestanding headers; the C library's documented wishes (`__need_size_t` and the like) |
| x86 intrinsics | Intel's Software Developer's Manual for what an instruction does, the Intrinsics Guide for names and types |
| Arm intrinsics | Arm C Language Extensions (ACLE) |
| Startup objects | System V gABI and the processors' psABI (`.init_array`, `.fini_array`); Itanium C++ ABI 3.3.6 (`__cxa_finalize`, `__dso_handle`) |
| Helpers | GCC's manual on libgcc's routines, IEEE 754, C Annex F and G, Arm's run-time ABI |
| Unwinder | Itanium C++ ABI, "Exception Handling" level I; DWARF 5, 2.5 and 6.4; the LSB on `.eh_frame`; AAPCS64 |

## Where we are

More exists than the Linux link uses.  Measured on x86-64, Debian's GCC 15 and clang 23:

| Part | Taken from GCC or clang today | Ours |
|---|---|---|
| Language headers | All but `<stdatomic.h>` | `headers/freestanding/` has 11, used for Windows and macOS.  `<stddef.h>` has no `__need_` protocol and no `max_align_t` in C++, which stops every C++ program; `<limits.h>` does not go on to libc's; `<unwind.h>` is missing |
| x86 intrinsics | All | Types, fences, MXCSR and cpuid: what `<windows.h>` reaches |
| Arm intrinsics | What ours lack | `<arm_neon.h>` with what the kernel uses, small `<arm_acle.h>`, `<arm_sve.h>`, `<arm_sme.h>` |
| `crtbegin*.o`, `crtend*.o` | All | `__dso_handle` alone (`runtime/linux/dso-handle.c`) |
| libgcc | All | 96 names in the trial's archive, nearly all that the code generator calls |
| Unwinder | `libgcc_s`, `libgcc_eh` | x86-64: `runtime/linux/unwind.c`, from the specifications.  arm64: none |

**A trial link.**  `src/runtime/` (but `complex-arithmetic.c`, which GCC refuses) was compiled with GCC
into one archive and linked by GNU ld with
no file of GCC's.  The C++ program has a thread, a `thread_local` with a destructor, and an
exception thrown through three frames.

| Program | Result |
|---|---|
| C with a 128-bit division | runs |
| C++, libc++ static | runs, catches; needs libc and its loader only |
| C++, libstdc++ shared | runs, catches |
| C++, libstdc++ static | runs, catches |
| C++, everything static | does not link: glibc's `libc.a` wants `__popcountdi2` |

So helpers and the unwinder are close on x86-64.  With v++ and vlink (`vtest own-toolchain`, 17
programs) 3 pass, and 14 stop at a named gap:
- in the headers, `max_align_t`, `PATH_MAX`, `__need_size_t`, `<unwind.h>` and the intrinsics;
- in `libvcc.a`, helpers that `src/runtime/` has and the Linux archive leaves out: complex arithmetic,
  `powi`, `_Float16` and `__float128`;
- without `crtbeginS.o` nothing calls `__cxa_finalize`: a program that closes a C++ library crashes when
  it ends.

**Helpers demanded.**  Of what libgcc defines and we do not, `libc.a` wants `__popcountdi2` and
`libstdc++.a` wants `__udivmodti4`; `libm.a`, `libc++.a` and `libc++abi.a` want nothing.  229 of
libgcc's names are decimal floating point (`__bid*`), which nothing measured asks for.

**Intrinsics demanded**, by names in the sources, whatever the `#if` around them:

| Project | Names | `_mm_` | `_mm256_` | `_mm512_` |
|---|---|---|---|---|
| Skia | 233 | 101 | 81 | 50 |
| Stockfish | 88 | 40 | 28 | 19 |
| Abseil | 44 | 39 | 5 | 0 |
| Protobuf | 37 | 19 | 18 | 0 |
| OpenTTD | 36 | 35 | 0 | 0 |
| PostgreSQL | 36 | 18 | 0 | 17 |
| **All of these** | **342** | | | |
| Highway | 2272 | 779 | 763 | 722 |

clang's headers have about 7400.  Highway wraps nearly every instruction, so it measures
completeness and does not choose the order.

## Design

**One archive, `libvcc.a`, for each target**, with a member for each helper family, so that a program
gets what it calls.  It has the helpers and the unwinder.  `libvccrt.a` (MinGW) and `vccrt.lib` (MSVC)
are the same sources under other names and stay as they are.

**Startup objects are two small files**, `vccbegin.o` and `vccend.o`, or none if vlink can do the work.
What is left of `crtbegin.o`'s job today:
- `__dso_handle`, hidden, one for each program and shared object;
- in a shared object, `__cxa_finalize(__dso_handle)` when it is unloaded, so that `dlclose` runs its
  destructors.  We do not have this;
- nothing for `.ctors`, transactional memory or frame registration: `.init_array` and
  `.eh_frame_hdr` replaced them.  An object that still has `.ctors` is an error that says so.

**One unwinder for each exception.**  An `_Unwind_Context` is private to the unwinder that made it, and
a personality routine reads it by calling `_Unwind_GetIP` and the rest.  If those calls reach another
unwinder the program breaks.  This happens when a program with ours loads a shared object that uses
`libgcc_s.so.1`.  The trial worked because the program's symbols came before the library's; `dlopen`
with `RTLD_DEEPBIND`, hidden symbols or a shared object of ours in a program of GCC's may not.  So:
- a program linked with libc++ statically, or with no C++ library, takes ours;
- a link with a shared library that itself needs `libgcc_s.so.1` keeps using that one, since the
  library brings it anyway and no compiler has to be installed for it;
- a shared object of ours must not export its unwinder.
OT3 tests these cases before the rule is made final.  glibc also loads `libgcc_s.so.1` by itself for
`pthread_cancel` and `backtrace`.  That is libc's need, and OT3 records what happens without the file.

**Headers are written by hand for the language, and from a table for the processors.**  An intrinsic is a
row: name, types, feature, and the operation or instruction.  A generator writes the header, so each
name has one source and a test can walk the table.  An intrinsic with a plain meaning is written
in vector operators, which the optimizer sees; the others use the builtins the front ends have.  The
generator is C++ below `vtest --gen`, not a script.

**Where they are found.**  The headers are looked for in the source tree today (`VCC_INCDIR`).  They and
the archives go in one directory found from the running program, which is also what a package needs
(gate G9).

**Which driver.**  The library's toolchain search ([#1775](https://github.com/jdahlin/vroom/pull/1775))
gets the parts as an installation of its own, `vroom`, beside `Gcc`.  The old driver is not changed.
Until the owner has reviewed that piece, the parts are tested by naming them on the command line
(`-nostdinc`, `-nostartfiles`, `-nodefaultlibs`).

## Steps

Each step lands by itself and leaves the default as it was until OT7.

| Step | What | Done when |
|---|---|---|
| OT0 | **The measure**, `vtest own-toolchain`: programs compiled, linked and run with files that the suite names, which are libc's, libc++'s and ours.  The depfiles and the images are searched for any other.  What is missing is in the program that asks for it, `xfail kind=NAME` | done for x86-64, in CI at `-O0` and `-O2`; arm64 with OT5 |
| OT1 | **Language headers for Linux**: `headers/freestanding/` with glibc and musl, the `__need_` protocol, `<unwind.h>`; `<tgmath.h>` where libc has none (glibc has) | the C and C++ suites compile with no compiler header but ours; every header of glibc, musl and libc++ compiles alone |
| OT2 | **Startup and helpers, x86-64**: `vccbegin.o`, unloading, `__popcountdi2` and `__udivmodti4` with their families, complex arithmetic and the small floats in the Linux archive | the trial's five programs, built by v++ and vlink, run; a closed shared object runs its destructors |
| OT3 | **Unwinder, x86-64**: the cases under "One unwinder"; `_Unwind_Backtrace`, forced unwinding, signal frames; the time of a throw against libgcc's | `eh`, `cxx-run` and the new cases pass with ours; the numbers are here |
| OT4 | **SSE to SSE4.2, then AVX, AVX2, BMI and FMA**: the table, its generator, the families the six projects name | the six projects build with our headers, but for their AVX-512 files |
| OT5 | **arm64**: the unwinder's registers and entry points (with pointer authentication's return addresses), `long double` helpers (binary128 there), outline atomics for objects made by others | OT2's and OT3's tests pass on arm64 |
| OT6 | **NEON and ACLE** from the same generator, in place of the hand-made subset | the projects' arm64 builds use our headers |
| OT7 | **Ours by default** in the library's toolchain search, GCC's only when asked for (`--rtlib=libgcc`, `--unwindlib=libgcc`).  `-lgcc`, `-lgcc_eh` and `-lgcc_s` on a command line are answered by `libvcc.a` when there is no GCC | OT0 passes with nothing missing on both processors |
| OT8 | **AVX-512**, then what Highway still lacks | Skia, Stockfish and PostgreSQL in full; then Highway's own tests |

OT1 and OT2 need nothing of each other, nor does OT4 of OT2 and OT3.  OT5 follows OT3, OT6 follows OT4.
OT7 waits for #1775.

## Tests

- **Helpers**: `src/test/vccrt`'s program gives each helper special values and random ones.  Its digests
  are recorded and checked by a vtest suite; the comparison with compiler-rt is made by hand when a
  helper is added.
- **Intrinsics**: from the table, one case for each row, run on recorded inputs at `-O0` to `-O3`
  (`vtest x86-intrinsics` has the form).  A row for a processor the machine does not have is compiled only.
- **Unwinder**: the `eh` suite, and call frame information made to be difficult: expressions, a frame
  without a frame pointer, a signal handler, a frame with no entry (which must end in `terminate`).
- **Bad input**: the unwinder reads tables from other people's objects; its `.eh_frame` reader is fuzzed.

## Risks

- **Mixed unwinders** crash rather than misreport.  This is why OT3 comes before any default changes.
- **Headers show the front ends' gaps.**  What our builtins lack is mended in the compiler
  ([PLAN-x86-vir.md](PLAN-x86-vir.md)), not worked around in a header.
- **Rounding modes.**  The helpers round to nearest and raise no flags (`runtime-internal.h`).  On x86-64
  few programs see that.  On arm64 it is `long double` arithmetic, so OT5 has to read the mode and
  set the flags.
- **Code copied from clang is already here**: the x86 stencils are clang's machine code
  (`arch/x64/codegen/x86-stencils.h`).  They need no clang when running, but break rule 2.  XV6 of
  PLAN-x86-vir.md deletes them.

## Not in this plan

libc and libc++; the sanitizers' and the profiler's run time; `libatomic` until a project asks for it;
decimal floating point, split stacks and nested functions' trampolines; the tables of predefined macros
and `__has_*` answers, which were taken from clang once and are allowed to be.

## For the owner to decide

1. On a machine with both libraries, does plain `v++` keep libstdc++?  Proposed: yes, as clang does.
   libc++ is chosen when there is no libstdc++.
2. Is the ban on reading GCC's and LLVM's source for this work right as rule 2 has it?  Proposed: yes; it
   costs some time and keeps the MIT licence simple.

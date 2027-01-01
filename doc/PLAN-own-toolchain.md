# No GCC and no clang on the machine

Open steps with an issue: [#2064](https://github.com/jdahlin/vroom/issues/2064), [#2117](https://github.com/jdahlin/vroom/issues/2117), [#2118](https://github.com/jdahlin/vroom/issues/2118), [#2212](https://github.com/jdahlin/vroom/issues/2212), [#2214](https://github.com/jdahlin/vroom/issues/2214).

Status (2026-12-30): OT0 to OT6 are done (`vtest own-toolchain` on both processors, `vtest x86-headers`, `vtest arm-headers`);
the default (OT7) and AVX-512 (OT8) are open.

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
| Language headers | All but `<stdatomic.h>` | `headers/freestanding/` has all of them, with libc's conventions (OT1); used for Windows and macOS, and on Linux by `vtest own-toolchain` until OT7 |
| x86 intrinsics | All | `headers/x86/`: SSE to SSE4.2, AVX, AVX2, FMA, F16C, BMI, AES, PCLMUL: 909 intrinsics, from a table (OT4) |
| Arm intrinsics | Nothing | `<arm_neon.h>` and `<arm_acle.h>`: 4,406 intrinsics, from a table (OT6); small `<arm_sve.h>`, `<arm_sme.h>` |
| `crtbegin*.o`, `crtend*.o` | All | What they did, in `libvcc.a` (`runtime/linux/dso-handle.c`, OT2) |
| libgcc | All | `libvcc.a`: all that the code generator and the C and C++ libraries call (OT2) |
| Unwinder | `libgcc_s`, `libgcc_eh` | x86-64: `runtime/linux/unwind.c`, from the specifications, for both processors (OT3, OT5) |

**A trial link.**  `src/runtime/` (then without `complex-arithmetic.c`, which GCC refused) was compiled with GCC
into one archive and linked by GNU ld with
no file of GCC's.  The C++ program has a thread, a `thread_local` with a destructor, and an
exception thrown through three frames.

| Program | Result |
|---|---|
| C with a 128-bit division | runs |
| C++, libc++ static | runs, catches; needs libc and its loader only |
| C++, libstdc++ shared | runs, catches |
| C++, libstdc++ static | runs, catches |
| C++, everything static | runs, catches (since OT2) |

Linked by vlink the five run too (the one with a shared libstdc++ since OT3).

With v++ and vlink, all of `vtest own-toolchain`'s programs pass on x86-64, with nothing expected to fail.

**Helpers demanded.**  `libvcc.a` has every helper that v++ calls and that `libc.a`, `libm.a`,
`libstdc++.a`, `libc++.a` and `libc++abi.a` want.  229 of libgcc's names are decimal floating point
(`__bid*`), which nothing measured asks for.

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

**There is no startup object.**  What is left of `crtbegin.o`'s job is in one member of `libvcc.a`
(`runtime/linux/dso-handle.c`):
- `__dso_handle`, hidden, one for each program and shared object.  Code that registers a destructor names
  it, so an image that needs the member gets it, and no other does;
- `__cxa_finalize(__dso_handle)` when the image is unloaded, so that `dlclose` runs its destructors.  It is
  in `.fini_array.65534`: the array runs from its end, so the image's destructor functions of default
  priority run first, as with GCC's;
- nothing for transactional memory or frame registration: `.eh_frame_hdr` replaced it.  An object with
  `.ctors` or `.dtors` is an error of vlink's that says so, unless a `crt*.o` in the link has them too.

**One unwinder for each exception.**  An `_Unwind_Context` is private to the unwinder that made it, and
a personality routine reads it by calling `_Unwind_GetIP` and the rest.  Shared C++ libraries and glibc
(`pthread_cancel`, `pthread_exit`, `backtrace`) use `libgcc_s.so.1`'s; an image of ours has its own, hidden.
Both can be in one process, so ours gives way (`runtime/linux/unwind.c`, "two unwinders"), and the link
needs no rule:
- a throw goes to `libgcc_s.so.1`, when that is loaded, before a personality routine of another image is
  called; only the search has begun, and it changes nothing;
- `_Unwind_Resume` continues in the unwinder the exception came from, which a tag in it says;
- `_Unwind_Get*` and `_Unwind_Set*` pass a context that is not ours on;
- images of ours read each other's contexts: the layout has a number, which a change to it changes.

One program that uses all of it gives the same with libstdc++ and libc++, shared and static, linked by
vlink, lld and GNU ld.  Not handled: LLVM's `libunwind.so.1`, and an exception that crosses into a library
linked with `-static-libgcc`; ours stops there when it is handed their context.

**Without `libgcc_s.so.1`** on the system, programs with ours throw and catch.  glibc's `backtrace` then finds
no frames, and its `pthread_cancel` and `pthread_exit` end the program with a message; a static program needs no such file.
Whether to provide one under that name is OT7's question.

**The time of a throw** (x86-64, clang's libc++abi in each, best of 7 rounds, 2026-12-29, on a loaded machine):

| | libgcc_s | ours before OT3 | ours |
|---|---|---|---|
| caught by the caller | 408 ns | 489 ns | 390 ns |
| through 10 frames | 1.32 us | 1.70 us | 1.07 us |
| through 50 frames | 4.6 us | 6.3 us | 3.8 us |
| through 10 frames with a cleanup each | 3.5 us | 3.6 us | 2.8 us |
| through 50 | 16.2 us | 16.9 us | 12.4 us |
| 10 with a cleanup, in 4 threads at once | 3.8 us | 10.9 us | 3.1 us |

The archive is built by clang there.  Built by v++ at `-O2` it is about a third slower, behind libgcc_s in most rows.

**Headers are written by hand for the language, and from a table for the processors.**  An intrinsic is a
row: name, types, feature, and the operation or instruction.  A generator writes the header, so each
name has one source and a test can walk the table.  An intrinsic with a plain meaning is written
in vector operators, which the optimizer sees; the others use the builtins the front ends have.  The
generator is C++ below `vtest --gen`, not a script.

For x86 the table is `src/headers/x86-intrinsics.txt`, which says its own format, and `vtest --gen intrinsics` writes
`src/headers/x86/`.  Left out: the `__m64` intrinsics (MMX; nobody asks for them), Intel's vector mathematics library, AVX-512 and
the later 256-bit families (OT8).  For arm64 it is `src/headers/arm-intrinsics.txt`, whose rows are patterns over types and vector lengths.  Names and
types are from Arm's C Language Extensions and their database (Apache-2.0).  Most rows are the instruction
in an asm statement and not a vector operator, against the rule above: on arm64 many of those are still split into
scalars ([#2212](https://github.com/jdahlin/vroom/issues/2212)).  Left out: 8-bit floating point, `vluti`, `vldap1`/`vstl1`,
`famin`/`famax` and big-endian.  A C++ file with `<arm_neon.h>` alone takes 0.04 s.

`v++ -fsyntax-only` of `<immintrin.h>` takes 6 ms in C and 16 ms in C++; with clang's headers 22
and 108, which have AVX-512 too.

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
| OT0 | **The measure**, `vtest own-toolchain`: programs compiled, linked and run with files that the suite names, which are libc's, libc++'s and ours.  The depfiles and the images are searched for any other.  What is missing is in the program that asks for it, `xfail kind=NAME` | done, in CI at `-O0` and `-O2` on both processors |
| OT1 | **Language headers for Linux**: `headers/freestanding/` with glibc and musl, the `__need_` protocol, `<unwind.h>`; `<tgmath.h>` is libc's | done: every header of C, POSIX, glibc and libc++ alone, in `vtest own-toolchain`; musl's by hand (1.2.5); values and types of the macros equal clang's in eight editions; the C and C++ suites with them in the place of clang's |
| OT2 | **Startup and helpers, x86-64**: unloading, `__popcountdi2` and `__udivmodti4` with their families, complex arithmetic, the small floats, `__float128` and the processor's features in the Linux archive | done: the trial's five programs, built by v++ and vlink, run; a closed shared object runs its destructors; the helpers' results are recorded, and equal when clang, GCC or v++ builds the archive |
| OT3 | **Unwinder, x86-64**: the cases under "One unwinder"; `_Unwind_Backtrace`, forced unwinding, signal frames; the time of a throw against libgcc's | done: `eh` and `cxx-run` at every level, by hand with ours in libgcc's place; cancelling, two images, signals and hand-written tables in `vtest own-toolchain`; the numbers are above |
| OT4 | **SSE to SSE4.2, then AVX, AVX2, BMI and FMA**: the table, its generator, the families the six projects name | the six projects build with our headers, but for their AVX-512 files |
| OT5 | **arm64**: the unwinder's registers and entry points (with pointer authentication's return addresses), `long double` helpers (binary128 there), outline atomics for objects made by others | done: OT2's and OT3's tests pass on arm64 at `-O0` to `-O3` (under qemu; `fuzz-unwind` has run on x86-64 only).  It took `-shared` for arm64 in `vlink`, and the types glibc's `<math.h>` names in sema2 |
| OT6 | **NEON and ACLE** from the same generator, in place of the hand-made subset | done: `vtest arm-headers` at `-O0` to `-O3`, and built for arm64 with our headers, their own tests run under qemu (2026-12-30): PostgreSQL (663 tests), Skia (`dm`), OpenTTD, abseil, protobuf (built only), simdutf, CRoaring, FastPFor, simdcomp, streamvbyte, fastbase64; Stockfish's `bench` counts the nodes x86-64's does; simdjson passes 178 of 180 (one known on x86-64 too, one written for an x86 host) |
| OT7 | **Ours by default** in the library's toolchain search, GCC's only when asked for (`--rtlib=libgcc`, `--unwindlib=libgcc`).  `-lgcc`, `-lgcc_eh` and `-lgcc_s` on a command line are answered by `libvcc.a` when there is no GCC | OT0 passes with nothing missing on both processors |
| OT8 | **AVX-512**, then what Highway still lacks | Skia, Stockfish and PostgreSQL in full; then Highway's own tests |

OT1 and OT2 need nothing of each other, nor does OT4 of OT2 and OT3.  OT5 follows OT3, OT6 follows OT4.
OT7 waits for #1775.

## Tests

- **Helpers**: `src/test/vccrt`'s program gives each helper special values and random ones.  Its digests
  are recorded (`digests.h`) and checked by `vtest own-toolchain`; the comparison with compiler-rt and
  libgcc is made by hand when a helper is added.
- **Intrinsics**: from the table, one case for each row, run on recorded inputs at `-O0` to `-O3`
  (`vtest x86-headers`), from C and C++.  The digests of the results are recorded from clang 23's headers and from
  GCC 15's, which agree on all 883; the 26 rows whose result the guide leaves open, or that read the machine's state, are called
  only.  A row for a processor the machine does not have is compiled only.  `vtest arm-headers` does the same for arm64;
  its 4,406 digests are from GCC's headers.
- **Unwinder**: `vtest own-toolchain`: call frame information made to be difficult (`frames.c`), a signal
  handler, a frame with no entry (which ends in `terminate`), `pthread_cancel`, two images.
- **Bad input**: the unwinder reads tables from other people's objects; `fuzz-unwind` fuzzes its reader.

## Risks

- **Mixed unwinders** crash rather than misreport.  What ours cannot pass on is under "One unwinder".
- **Headers show the front ends' gaps.**  What our builtins lack is mended in the compiler
  ([PLAN-x86-vir.md](PLAN-x86-vir.md)), not worked around in a header.
- **Rounding modes.**  On x86-64 the helpers round to nearest and raise no flags (`runtime-internal.h`),
  which few programs see.  On arm64, where they are `long double` arithmetic, they follow FPCR and set FPSR
  (`quad-environment.c`).
- **Code copied from clang is already here**: the x86 stencils are clang's machine code
  (`arch/x64/codegen/x86-stencils.h`).  They need no clang when running, but break rule 2.  XV6 of
  PLAN-x86-vir.md deletes them.

## Not in this plan

libc; libc++, whose replacement is proposed in [PLAN-std-library.md](PLAN-std-library.md); the sanitizers' and the profiler's run time; `libatomic` until a project asks for it;
decimal floating point, split stacks and nested functions' trampolines; the tables of predefined macros
and `__has_*` answers, which were taken from clang once and are allowed to be.

## For the owner to decide

1. On a machine with both libraries, does plain `v++` keep libstdc++?  Proposed: yes, as clang does.
   libc++ is chosen when there is no libstdc++.
2. Is the ban on reading GCC's and LLVM's source for this work right as rule 2 has it?  Proposed: yes; it
   costs some time and keeps the MIT licence simple.

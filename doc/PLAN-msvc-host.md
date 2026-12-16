# Building vcc with MSVC (host port)

Goal: every vcc tool compiles and runs with MSVC (`cl`, Visual Studio 2026
Build Tools) on Windows x64, in the same source tree, with no `#ifdef _WIN32`
scattered through the code.  Why: native Windows hosting, and `cl` as a
compile-speed reference for vcc (the VM of `env/windows/` is where it runs).

## Method: a small host layer

- Code calls `port/` (and `common/`) interfaces; it never names pthread, mmap,
  `unistd.h` or Win32.
- An interface that must be inline for speed (locks) is a header pair with
  one name: `include/host-posix/host/X.h` and `include/host-windows/host/X.h`;
  the build puts one root on the include path (`host_layer` in
  `src/CMakeLists.txt`, `/I src/include/host-windows` for `cl`), so
  `#include <host/X.h>` needs no `#ifdef`.  `port/X.h` names the host's
  calls once for the tree.
- An interface that may be out of line is one header and one `.cpp` per host
  (`port/posix/`, `port/windows/`), chosen in `port_SRC`.
- What a host cannot do is an empty function of the interface (a QoS class, a
  prefetch hint), not a conditional at the call site.
- Mechanical renames (`pthread_mutex_lock` to `port::mutex_lock`) are scripted
  and reviewed as a diff; no compatibility headers that fake POSIX on Windows.
- Language extensions (GNU attributes, `__builtin_*`, `__int128`) go through
  `common/` macros and functions, one definition each, per compiler.

## GCC: a second opinion, not a target

vcc stays a clang-built tree.  GCC (Linux x86-64, `src/scripts/host-syntax.py
--compiler gcc`) is a second compiler for the host layer, beside MSVC: a layer
that both accept, and that clang accepts, is not written around one compiler's
extensions.  Its scope is `port/`, `common/` and `include/host-*`; the rest of
the tree (clang-only builtins and traits in the C++ front end, GNU designated
array initializers, `__builtin_shufflevector`, ...) is not ported for GCC.
Portable spellings found on the way are taken when they are small and clang
keeps its code (`thread_local`, `static_assert`, `std::is_*_v`, a portable
bit reverse); nothing is added for GCC alone.

## Measure

`src/scripts/host-syntax.py` (run on Windows: `uv run bench\host-syntax.py`): `cl
/Zs` on every `.cpp` outside `test/`, the first error of each file grouped.
Baseline (2026-12-11, 767 files): 8 compile with `cl`, 30 with `g++` (420 after the portable spellings above).

## Steps

| Step | What | Status |
|---|---|---|
| H0 | The harness | done |
| H1 | Locks, condition variables, once, threads: `port/sync.h`, `host/threads.h`; `pthread_*` calls renamed (stack-guard, performance counters, lextest and `pthread_sigmask` stay for H3) | done |
| H2a | File descriptors, paths, stat, directories, read-only file mappings: `port/fd.h`, `host/file.h` (a `Dir` is a descriptor on POSIX, an index into a path table on Windows; `FileStat` has the names of `struct stat`); POSIX calls renamed to `port::fd_*`, `port::path_*`; `<unistd.h>`, `<fcntl.h>`, `<sys/stat.h>` left out of the tree | done |
| H2b | Processes, sockets, poll, signals (`spawn.h`, `poll.h`, vccd, vbuild, the shim) | |
| H3a | Anonymous memory: `port/memory.h` (`memory_map`, `memory_map_at`, `memory_unmap`, `memory_reset`, `memory_advise_huge`, `page_size`), `fd_map_padded`, `fd_map_write`, `path_remove_at`; `vreserve` lost its flags argument; `image-zone.cpp` (heap snapshots) stays POSIX-only | done |
| H3 | Address space (`reserve`, `mmap` flags in `job-regions.h`), stack bounds, perf counters | |
| H4a | Attributes and scoped resources: `host/attributes.h` (`VNOINLINE`, `VALWAYS_INLINE`, `VCOLD`, `VNORETURN`, `VUNUSED`, `VFORMAT`, `VUSE`, ...), `common/startup.h` (`AtStartup`/`AtExit` for `constructor`/`destructor`), `common/scoped-cleanup.h` as RAII (`AutoFree`, `AutoFd`, `Lock`, `ScopeExit`, `port::MappedFile`) instead of `__attribute__((cleanup))` | done |
| H4b | Language: `common/int128.h` (`Int128`/`UInt128`: `__int128` on clang/gcc, a class on MSVC), `common/checked-arithmetic.h` over `host/overflow.h`, `port/strings.h` (`string_compare_nocase`) | done |
| H2c | `port::File` (move-only descriptor with factories, replaces `common::AutoFd`); next: `Directory`, `Path`, `MemoryMap` | in progress |
| H4c | Language: `__typeof__`, `__builtin_*` left (`va_*`, `offsetof`, `bit_cast`, `return_address`, `setjmp`), GNU designators, statement expressions in the front end | |
| H5 | Build: CMake with `cl`/clang-cl, link, run the unit tests | Done for `v++`, `virtest`, `vlink`, `vasm` (`src/msvc.cmake`, CMake + Ninja, `cl`); `src/scripts/msvc-cmake.sh` builds in the VM. vccd, vbuild, vas, vcc shim, viralloc not yet |
| H6 | The suites that run on Windows: `src/scripts/*-test.py`, `vcc-ctests.py` | `src/scripts/msvc-same.py` (MSVC tool vs the Linux build, same bytes): v++ 537/537 objects identical, vlink 537/537 (the sync script makes once_sym.h a symlink on the VM disk), vasm 113/113; `vtest suite vir` on `virtest.exe` 469/469. `src/scripts/msvc-same.py --tool cxx`: the C++ run suite (src/test/cxx/run, 2798 files) compiled at -O2 for x86-64: 2798/2798 objects identical to the Linux build (found: `numeric_limits` of the Windows Int128, a call's operands built in an order cl chose, the stack size).  `src/scripts/msvc-asm.sh DIR FILE` diffs one file's assembly or VIR (`DUMP=canon`) against Linux.  `src/scripts/msvc-diag.py`: the 368 diagnostics snapshots (src/test/diag) match on the MSVC v++.  Open: and the flake is fixed (the first write into a fresh lazy range, a `rep movs` that faulted, was lost in the VM: the first chunk is committed at reserve; 300 of 300 runs equal).  v++ is now 535/537 |

## Keeping Windows working: the rules

Two nets hold what the port has fixed.

- `vtest check host-portability` (text rules, `--check` in CI once wired): GNU
  attributes, `__int128`, `__typeof__`, `__thread`, inline asm, case ranges,
  array designators, `?:`, statement expressions, flexible and zero-length
  arrays, `#pragma GCC/clang`, POSIX headers outside the host layer, host
  macros (`__linux__`, `__x86_64__`, ...), `long` in sizes and formats,
  hard-coded `/tmp`, `/dev/null`, `/proc`, POSIX-only calls.  A rule is
  ENFORCED when its count is zero; the others are the to-do list.
- `.clang-tidy` custom checks `win-*` (AST): `win-no-vla`,
  `win-no-gnu-conditional`, `win-no-statement-expression` are on;
  `win-no-long`, `win-no-posix-only-call`, `win-no-label-address`,
  `win-no-asm`, `win-no-flexible-or-zero-array` are defined and join
  `Checks` in the commit that fixes their last finding.
- `src/scripts/host-syntax.py --compiler msvc` is the compile itself: the number of
  files `cl /Zs` accepts (the fix list: first error per file in
  `build/host-syntax-msvc.json`); `src/scripts/cl-errors.py FILE...` shows every error.


## What this is not: the MSVC ABI

The MSVC-built vcc is a host port: it compiles for the same targets as the
Linux build, so it emits the Itanium mangling and the System V and AAPCS64
ABIs (and MinGW's Itanium-on-Microsoft-x64 for the paused Windows target).
Targeting `x86_64-pc-windows-msvc` (the `?f@@YAHH@Z` mangler, MSVC class and
vtable layout, RTTI and exception tables, the CRT) is a separate plan.

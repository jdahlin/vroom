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

vcc stays a clang-built tree.  GCC (Linux x86-64, `bench/host-syntax.py
--compiler gcc`) is a second compiler for the host layer, beside MSVC: a layer
that both accept, and that clang accepts, is not written around one compiler's
extensions.  Its scope is `port/`, `common/` and `include/host-*`; the rest of
the tree (clang-only builtins and traits in the C++ front end, GNU designated
array initializers, `__builtin_shufflevector`, ...) is not ported for GCC.
Portable spellings found on the way are taken when they are small and clang
keeps its code (`thread_local`, `static_assert`, `std::is_*_v`, a portable
bit reverse); nothing is added for GCC alone.

## Measure

`bench/host-syntax.py` (run on Windows: `uv run bench\host-syntax.py`): `cl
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
| H5 | Build: CMake with `cl`/clang-cl, link, run the unit tests | |
| H6 | The suites that run on Windows: `bench/*-test.py`, `vcc-ctests.py` | |

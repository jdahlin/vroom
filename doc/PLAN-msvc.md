# Windows x64 MSVC target and self-hosting

(Scripts named here that are no longer in the tree: `msvc-same-wine.py`, `vcc-msvc-throw.py`, `vcc-msvc-interop.py`.)

**Goal:** Build vcc for Windows x64 with the Microsoft C++ ABI and Microsoft
headers and libraries, run it on Windows, and use it to build itself and pass
the applicable test suites. MSVC on the Windows VM is the reference for ABI
and behavior; clang's MSVC target is a second oracle. The product must not
require clang or LLVM at runtime.

**State (2026-12-25): C++ on sema2 makes code for Windows, without exceptions.**  Microsoft's names
(`sema2/lower/microsoft-*.cpp`, SPEC-msvc-mangling.md), member functions' class results, constructors' and destructors'
symbols and results, array cookies, class layout (SPEC-msvc-layout.md), virtual tables, thunks, type information, and the
initialization and destruction of global, inline and `thread_local` variables ([msvc.initializer]) are made
and tested; what needs a landing pad is refused (`src/test/cxx/target/msvc-refused.cpp`).  Those were written on the first
C++ analysis, which is deleted; with it a self-hosted `v++` was made (last at commit `289b103f21`, with its tests).
What is left is in TODO.md, R24-167.
The stages below record what was done then.

This extends the MinGW target in [PLAN-win64.md](PLAN-win64.md).  In CI only the header check runs: the
cross, run and judge jobs of `msvc.yml` are `if: false`.  `windows.yml` tests something else, vcc built by MSVC
([PLAN-msvc-host.md](PLAN-msvc-host.md)).  Scripts named below that are not in `src/scripts/` are in the git history.

## Stages

- **M0 — reference and baseline (started):** Establish repeatable native MSVC
  object and execution tests, record tool versions, and compare clang's target.
  `vtest cxx-target` checks the first symbol fixtures against both the
  `microsoft-symbols` developer dump and a clang-compatible compiler. The
  expected symbols were checked against cl 19.52.37025 in the Windows VM and
  clang 23 on Linux. `SPEC-msvc-mangling.md` records the implemented rules,
  sources and fixture coverage; source comments cite its rule labels.
  `src/scripts/cxx-mangle-msvc.ps1` runs the same fixture
  expectations against cl and dumpbin in an x64 MSVC developer shell, using
  a private temporary directory for the objects. The VM's existing virtiofs
  share is configured independently of this checkout.
- **M1 — target (started):** Both `--target=TRIPLE` and `-target TRIPLE`
  now select the same target. Windows x64 C++ syntax analysis models LLP64
  (32-bit `long`, 64-bit pointers, 16-bit `wchar_t`, and Windows
  `size_t`/`ptrdiff_t`); MSVC additionally selects binary64 `long double`,
  target-specific predefines and the Microsoft record layout. C syntax analysis
  also models binary64 `long double` and Microsoft bit-fields. MSVC headers,
  object output, startup and diagnostics remain. Verify C
  objects and interoperability before enabling object generation. The native VM test
  `vcc-msvc-interop.py` (since removed) linked C objects compiled for MinGW with MSVC
  objects in both directions and ran them under the MSVC CRT. Integer and
  floating-point arguments, stack and variadic arguments, callbacks, small and
  16-byte aggregate returns passed at -O0 through -O3 on MSVC 19.52. The test supplies
  `main` from MSVC: vcc's MinGW `main` references `__main`, which the MSVC CRT
  does not supply. This does not establish Microsoft target or C++ ABI support.
- **M2 — C++ ABI:** Microsoft mangling, class layout, member pointers, virtual
  dispatch, initialization and destruction, exceptions and RTTI. Check each
  independently against MSVC; reject unsupported cases instead of emitting
  Itanium names or layouts. Started: a separate mangler and developer dump
  cover namespace-scope functions and variables with fundamental types,
  nested pointers and references to fundamental types in parameters and
  returns, function pointers and references (including nested and noexcept
  types), pointer variables, variadic functions, defined namespace-scope
  class, struct and union types, ordinary member functions and static data
  members, and name and parameter back-references. Member encodings cover
  access, static and virtual functions, cv-qualifiers and ref-qualifiers.
  Named constructors, ordinary destructors, enum and nested class names, and
  common overloaded operator
  names are covered; deleting destructor variants and the Microsoft object
  model are not implemented. Other
  productions are refused. An independent Microsoft class-layout calculator
  now covers plain records, unions, arrays, references and supported scalar
  types; it covers non-virtual single and multiple inheritance of non-empty
  bases (a base takes its whole size, tail padding included) and a single
  empty base, checked against clang's MSVC layouts; it refuses virtual
  bases, several empty bases, virtual functions, bit-fields, packing and
  other unimplemented rules. The MSVC target uses these for syntax analysis;
  neither component is wired to object generation.
- **M3 — libraries and tools (started):** vlink accepts COFF `/MERGE` and
  default-library exclusion directives and supplies the CRT enclave fallback.
  A `cl /MD` object and a mixed MSVC/vcc MinGW C program linked by vlink against
  MSVC 19.52 libraries both ran in the Windows VM. Late default-library
  exclusions are refused if they would require undoing a loaded archive.
  vlink also takes link.exe's command line (`/OUT:`, `/SUBSYSTEM:`, `/STACK:`, `/OPT:`, `/MAP:`,
  `/FORCE:UNRESOLVED`, `/LIBPATH:`, `/DEFAULTLIB:`, `/NODEFAULTLIB`, `/MERGE:`, `/ENTRY:`, `/DLL`,
  `/IMPLIB:`, `/DEBUG`, `/EXPORT:`, `/INCLUDE:`, `/ALTERNATENAME:`, `@file.rsp`, the LIB variable; the
  mode is chosen by an argument that is one of these, `src/platform/win/pe-options-msvc.cpp`),
  CRT archive members of machine 0, and SDK library names in any case. On Linux it links the 658 objects
  of vxx-self.exe with msvcrt/ucrt/vcruntime/kernel32 import libraries in 0.13 s (link.exe: about 7 s);
  that image runs in the VM, compiles a C file to the same object bytes as the link.exe-linked one, and
  the 14 unit tests of `src/test/common` and `src/test/port` linked by vlink pass there
  (`src/scripts/msvc-self.py --tests --vlink build/msvc-sdk`). `vtest build --msvc` compiles and links
  MSVC-target tests in one process (ld::ld_main); the PE image ran in the VM. vtest also builds for Windows as a vxx-self-style program (`src/bin/vtest/vtest.cpp`: the loader stays POSIX-only, `vtest run` starts each image as a process; `src/scripts/msvc-vtest.ps1`): on the VM, 400 `src/test/cxx/run` sources at `-j 1` compile and link in 2.5 s (362 built, 38 refused by the front end, 1.7 s compile + 0.8 s link) and the 362 images run in 3.7 s (13 non-zero exits not yet compared with an oracle). Parallel jobs (`-j 2` and up) fail on Windows (job-region mapping errors, `vir: loops`): open. Shape test:
  `vtest vlink-msvc-cmdline` (no Windows). Not done: `/OPT:ICF` folding (accepted, images 6 % larger
  than link.exe's), `/GL` objects, bigobj, CodeView/PDB (`/DEBUG` keeps symbols only), delay-load,
  manifests, the `src/test/cxx/run` set linked by vlink, and the extra vlink step in `msvc.yml`
  (that workflow is in PR #1323; `src/scripts/msvc-link-self.ps1 -Vlink PATH` is its hook). Microsoft headers and
  extensions, runtime and Windows driver integration remain. Exercise separately compiled C and C++
  objects across vcc and MSVC, including libraries and executable startup.
- **M4 — hosted build (started):** The host port landed in PR #1303;
  `doc/PLAN-msvc-host.md` records its separate H0–H6 status and test results.
  MSVC builds v++, virtest, vlink and vasm. The remaining tools and complete
  Windows-hosted suites are not yet finished.
- **M5 — self-host:** Build vcc on Windows using vcc, run the applicable suites
  on the resulting tools, and record reproducible commands and failures.

These stages overlap where useful. Status is not a claim that any later stage
works; establish and maintain test gates as support grows.

## Self-hosting on Windows (status 2026-12-12)

`src/scripts/msvc-self.py` compiles all of `src/print-sources.cmake` on Linux with
`v++ --target=x86_64-pc-windows-msvc`, links them with MSVC's `link.exe` in the VM
(`src/scripts/msvc-link-self.ps1`, plus `libvccrt.a` built by vcc for the target) and runs the unit
tests of `src/test/common` and `src/test/port` there (`src/scripts/msvc-unit-tests.ps1`).

- `vxx-self.exe` links with no unresolved symbol; it preprocesses, compiles C and C++ and its object
  for `src/common/fail.cpp` is byte for byte the Linux-hosted `v++`'s (under Wine, 2.5 s).
- 13 of 13 unit tests pass on Windows.
- `-O1` self-host: fixed.  `x64::vir_value_dies_at_reader` called a load's register dead after a
  compare when the load's only reader was a block argument whose parameter shares the register
  (a loop's invariant bound, carried through the loop); the fold into `cmpl slot` then dropped
  the load.  Reader branches with edge arguments no longer count.  Test:
  `src/test/cxx/run/loop-bound-reload-fold.cpp`.  The `-O1` vxx-self.exe compiles in 0.08 s
  natively and writes the Linux-hosted v++'s objects (8 sources compared under Wine).
- `msvc-same-wine.py`: the Windows-hosted `-O1` vxx-self.exe (Wine) against the Linux-hosted v++ on 410 of
  src/test/cxx/run: same objects, 0 differ.  It found the 1 MiB default stack (a deep case overflowed): linked with
  `/STACK:67108864`.
- `msvc-same-wine.py --suite vcc --ext c`: 483 of src/test/vcc (those without a path in their objects or Arm headers): 0 differ.
  It found `long double` lowered as the 16-byte x87 type on the Microsoft ABI (the analysis had 8 bytes): the front end's own
  `strtold`/`sqrtl` calls crashed.  `lower/types.cpp` lowers it as double there; `test/common/long-double-test.c` runs on Windows.
  14 of 14 Windows unit tests pass.
- `src/scripts/msvc-run-tests.ps1` (its Python driver, which ran the VM, is deleted; selection and verdict are `vtest msvc-run`): every src/test/cxx/run program that compiles for the target (2173 of 2350) is linked by
  link.exe in the VM and run natively; 33 s in all (vcvars once, a pool of 16 processes; the VM has no Defender).  2093 pass
  against clang++ on Linux; most of the 71 failures are the oracle's data model (LP64), so the oracle is now clang for
  x86_64-w64-mingw32 under Wine.  Found and fixed: new/delete mangling (`??2`, `??_U`, `??3`, `??_V`), non-trivial class
  by address on Win64, `__cxa_atexit` and the type_info vtables in libvccrt (Itanium object model on this target for now).
- Native result (compiled by `vxx-self.exe` in the VM, expected exit codes from clang for x86_64-w64-mingw32 under Wine,
  `--on-windows`): 2165 of 2272 pass, 0 unexpected failures, 13 oracle differences and 3 known
  gaps (the list of them is gone since 2026-12-16: every program must pass, see CI below).  Before the list: 2160 pass, 17 fail, 3 do not link.  Fixed on the way: constructor/destructor priorities
  (`.CRT$XCT`/`XTV`), a class prvalue built in place on the MS ABI, static destructors (`__cxa_atexit` through the CRT's
  exit table), a data member pointer is a 4-byte int in the lowering as in the layout.  The rest: tests that assume LP64
  or the Itanium layout (the oracle's), and what only the direct lowering to VIR does and Windows x64 still declines
  (`lower/definitions.cpp` `direct_declined`): arithmetic on `_Complex` (now an error, it added the pair's addresses),
  a temporary asm operand's destructor (`vir-direct-asm-temporary-operand`), and tail calls with by-address vector
  arguments (`sibling-calls` overflows the stack).  The direct lowering is now tried first for Windows x64 (vcc built by itself with it passes the native `cxx/run` suite compiled on Windows: 2169 of 2274, the rest the known list; the one crash it exposed was the direct builder's Linux TLS model, now `_tls_index`).  The harness now reports a source that did not compile on Windows (`COMPILE`): those are front end refusals for this target, each then listed as a gap.  A class with virtual bases now keeps the Itanium layout on this target (cl.exe's vbptr/vtordisp layout is not written, so it does not interoperate with MSVC-built code), which turned 26 of them into passes (the figures of that run: 2215 pass, 0 unexpected, 11 oracle differences, 51 gaps, of 2277 (2026-12-14, EW1 to EW3: 2261 pass, 0 unexpected, 16 oracle differences, 5 gaps (of 2282) (of 2281; layouts of repeated empty types done, 2026-12-13); `thread_local` with dynamic initialization then passed natively too through the lazy wrappers (`__tls_init`, a guard per thread, as on Linux): code of cl.exe that reads such a variable of vcc's directly, without the wrapper, would see it uninitialized until a TLS callback (`.CRT$XLD`, `_tls_used`) runs `__tls_init` on thread start; that callback is not written)).  What is left: 16 exceptions (`try`/`throw`), the rest single refusals (friend classes, thread_local dynamic initialization, computed goto, `__float128`, ...) (it declines
  variadic definitions, `va_arg`, `setjmp`, data member pointers, 128-bit and wide floats, exceptions).
  `__cpu_model` is in libvccrt (`src/runtime/cpu-model.c`).
- Not done: RTTI and exceptions for the MSVC ABI (vcc builds with `-fno-rtti -fno-exceptions`),
  SEH, the MS mangler for templates and special members, MSVC's own STL (`__vectorcall` types),
  `vcc` linking MSVC executables itself (vlink takes link.exe's command line since M3; the driver does not call it yet), the harnesses that need
  Python, clang or POSIX tools on Windows.

## CI on a Windows runner (`.github/workflows/msvc.yml`, status 2026-12-13: written, first run pending)

Status 2026-12-21: `cross`, `windows` and `judge` are `if: false` while sema2
replaces the C++ front end's analysis: v++ refused libc++'s `zip_view` in
vcc's own sources (a noexcept-specifier naming a later member).  `headers`
still runs.  Turn them back on when sema2 compiles vcc's sources.

Three jobs in `premerge.yml` (and `gate`'s needs), the same scripts as the local VM flow:

1. `headers` (windows-2025): `src/scripts/msvc-export-headers.ps1 -Out` copies the first five of vcvars' INCLUDE directories
   (MSVC, its VS include, UCRT, um, shared) into a one-day artifact (never committed: not redistributable).  The job
   also prints what the image has (clang++, link, vswhere, cores).
2. `cross` (Linux, the CI image): `cmake --workflow --preset msvc` builds v++, makes libc++'s headers for the target
   (`src/scripts/msvc-libcxx-headers.sh`: the image's libc++ with a `__config_site` for the Microsoft ABI, Win32 threads, no
   localization/filesystem), cross-compiles vcc's sources and the unit tests (`src/scripts/msvc-self.py --out`), and selects the
   cxx/run programs (`vtest --msvc-run emit`, `-n 150`).
3. `windows` (windows-2025): `link.exe` links `vxx-self.exe` and it runs (`msvc-link-self.ps1`, `msvc-run-self.ps1`); the
   unit tests of `src/test/common` and `src/test/port` link and run (`msvc-unit-tests.ps1`); `vxx-self.exe` compiles the
   selected programs, link.exe links them and they run, against the exit status of each test's own `.expect` file
   (`msvc-run-tests.ps1 -Compile`, judged by a Linux job, `vtest --msvc-run judge`; the `cross` job ships its vtest in the archive).

The scripts take `-Work/-Archive/-Root/-Self` (defaults: the VM's paths) and find vcvars with vswhere
(`src/scripts/msvc-common.ps1`).

There is no list of known failures: any result but `PASS` fails the job.  The selection is the `cxx-run` suite's: a program whose values
are the Microsoft ABI's has a twin in `src/test/cxx/run-msvc`, one the target has no form of says `cxx-run-requires: os!=windows`.
On 2026-12-16 all 2504 selectable programs passed under Wine, compiled with the job's flags and linked with lld-link.

Not covered by CI: `-n 150` of the 2350 programs (the VM runs all), the EH/interop tests that need cl.exe-built
objects (`vcc-msvc-throw.py`, `vcc-msvc-interop.py`: cl.exe is on the runner, not yet driven), the diagnostics
and mangling harnesses against cl.exe, and `msvc-same-wine.py`.

Found while writing it (fixed in #1316, 158ed6b6a): at `8ae6c93c8` nothing that includes `<type_traits>` compiled for the target (591 of 658
sources of `src/print-sources.cmake`): libc++'s `__max_align_impl : _AlignedAsT<Args>...` has several empty bases with `alignas`, which the
layout refused.

## Exceptions on the MSVC ABI (steps EW0-EW6; decided 2026-12-14: cl.exe-compatible tables)

Decision: vcc emits what cl.exe emits, so that a throw crosses object files
of both compilers and the MSVC STL's `std::exception` hierarchy works:
`.xdata` with `UNW_FLAG_EHANDLER` and `__CxxFrameHandler3` (the version-3
`FuncInfo`, magic `0x19930522`, uncompressed; vcruntime140 exports it, and
`__CxxFrameHandler4`'s compressed format is not needed), `_CxxThrowException`
with a `ThrowInfo`, and MS RTTI type descriptors (`??_R0`) for what is thrown
or caught.  The 16 gaps behind it were `cxx/run`'s `try`/`throw` tests.  The VIR side
(`invoke`, landing pads: `PLAN-vir-eh.md`) exists; this plan reuses it:

- EW0 (this text): the shape.  Cleanups and catch bodies become *funclets*,
  separate functions the unwinder calls with `rdx` = the parent's establisher
  frame (vcc's x64 frame is `rbp`-based and `.seh_setframe %rbp, 0`, so a
  funclet sets `rbp = rdx` and reads the parent's slots at the same
  offsets).  Anything a funclet uses from the parent must be in a frame slot,
  not a register: a VIR pass (`eh-prepare`, as LLVM's WinEHPrepare) demotes
  values live into a funclet to slots.  States come from `IPtoStateMap`
  (code ranges, no state variable), `UnwindMap` (state -> parent state +
  cleanup funclet), `TryBlockMap` and `HandlerType` (adjectives, type
  descriptor, catch-object frame offset, catch funclet which returns the
  address to continue at).
- EW1: `throw e` : `ThrowInfo`, `CatchableTypeArray`, `CatchableType`s (copy
  constructor, destructor), `??_R0` descriptors in COMDAT sections, the call
  of `_CxxThrowException`.  Test: a throw by vcc caught by cl.exe-built code
  (`vcc-msvc-throw.py`).  Status: done for integers, floating-point
  types, enumerations and classes with or without a destructor and
  non-virtual bases (a `CatchableType` per base), also with virtual
  functions or a copy constructor of their own (`ThrowInfo`'s first catchable
  names it; the handler copies the complete object by it) and object pointers
  (`int *`, `const char *`, a pointer to a class without bases; a second
  catchable makes `catch (void *)` take them, and a handler for a pointer type
  is given the pointer) (`lower/ms-exceptions.cpp`, behind `-fexceptions` on
  the MSVC target; the data uses a 4-byte image-relative relocation,
  `RawRelocation::image_relative`).  Classes with virtual bases get a catchable
  per virtual base at its constant offset in the thrown (most derived)
  object; the layout of such a class is the Itanium one (not cl.exe's), so it
  does not interoperate.  Pointers to functions and to classes with bases are
  refused with a reason.  A
  virtual call across vcc and cl.exe does not work (vcc's vftable is
  Itanium-ordered), so the interop test calls none.
- EW2: cleanups (`UnwindMap`, `IPtoStateMap`, the funclet, `.xdata` handler
  data in `platform/win/unwind.cpp`) : destructors run while an exception
  of cl.exe's passes through vcc frames.
  Design finding (2026-12-14): the assembler already writes `.seh_handler` and
  `.seh_handlerdata` (`as/coff-directives.cpp`, `platform/win/unwind.cpp`
  `coff_seh_handler`), and VIR already has `invoke` and landing pads for
  Itanium.  So EW2 can reuse those landing pads, as MinGW's GCC does
  (`__gxx_personality_seh0`): the `.xdata` names a vcc handler in libvccrt with
  the call-site table (LSDA) as its handler data; for an exception of cl.exe's
  (code 0xE06D7363) in the unwind pass the handler finds the call site, and
  runs the landing pad with `RtlUnwindEx`; the pad's resume continues the
  unwind to the frame the catch chose (kept per thread).  That needs no
  funclets, no `eh-prepare` pass and no FuncInfo tables for cleanups; the
  `__CxxFrameHandler3` tables stay for EW3 (catch in vcc frames), where cl.exe's
  throw must find vcc's handlers by type.
  Status: done for cleanups (landing pads of the direct VIR lowering;
  `__vccxx_handler` and `_Unwind_Resume` in `src/runtime/seh-handler.c` and
  `seh-pad.S`: in the unwind pass the handler runs a cleanup pad through
  `__vccxx_run_pad`, a function of its own on the stack below the unwinder's,
  which returns to the handler, and the handler answers CONTINUE_SEARCH).  `vcc-msvc-throw.py`: a vcc
  frame with two destructors between cl.exe's throw and its catch, at -O0..-O3.
  A `noexcept` function terminates (the pad's abort runs), checked natively
  (`f() noexcept { g(); }` called under a `catch (...)`).
- EW3 design (2026-12-14), on EW2's handler: the catch pads of the direct
  lowering keep their Itanium shape (`__cxa_begin_catch`, the type-index
  chain).  In the search pass `__vccxx_handler` matches the thrown type
  (`ExceptionInformation[2]` is the `ThrowInfo`; its `CatchableType`s hold the
  descriptor, the base's offsets) against the call site's catch types, whose
  LSDA entries name MS descriptors (`??_R0...`, image-relative) instead of
  `_ZTI`; on a match it copies the object (the `CatchableType`'s size and copy
  constructor) to the heap and `RtlUnwindEx`es to the pad with that copy in
  `rax`; `__cxa_begin_catch` returns it, `__cxa_end_catch` frees it, a rethrow
  is `_CxxThrowException(0, 0)` re-raising the saved record.  The throw side
  needs `ThrowInfo` for classes with bases, destructors and copy constructors
  (the 16 tests throw `Derived`, classes with destructors, ...).  Tests:
  `except.throw-unwind`, `vir-direct-handlers` first.
- EW3: `try`/`catch`, `catch (...)`, rethrow `throw;` in vcc frames, by the
  handler above (no `TryBlockMap`).  Status: done (`except.*` tests natively,
  `vcc-msvc-throw.py`).  `std::current_exception` helpers are open.
- EW4: `noexcept` (terminate funclet), exception specifications, a destructor
  that throws, `function-try-block`.
- EW5: the 16 tests natively; `vtest cxx-run`'s EH tests as the Linux side.
- EW6: cross-checks against cl.exe: the same tests built by cl.exe and by vcc
  run in the VM with the outputs compared; the MS STL's `<exception>`.

Not planned: SEH (`__try`/`__except`), `/EHa`, `__CxxFrameHandler4`.

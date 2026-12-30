# Windows x64 as a target: MinGW-w64 (`x86_64-w64-mingw32`)

(Scripts named here that are no longer in the tree: `vccrt-test.py`.)

vcc compiles, assembles and links C for MinGW-w64 with nothing from LLVM or GCC: `vlink` writes the PE image, `libvccrt.a`
(`src/runtime/`) stands in for compiler-rt and libgcc, and only the sysroot (headers, CRT, import libraries) comes from
mingw-w64.  The sections below are the design as built, by the step names the source cites.  The MSVC flavour is
[PLAN-msvc.md](PLAN-msvc.md).

## State (2026-12-24)

Built: WIN1 to WIN7R.  Its CI is off: `.github/workflows/win64.yml` is `if: false` and names a preset and scripts that no
longer exist, and no job builds the runtime library, so nothing here has been tested in CI since 2026-12-03.
Left:

- Repair the workflow or delete it (#2054); run suites natively on a Windows runner.
- zlib, SQLite and FFmpeg for this target through `packages/` with a Windows triplet.  FFmpeg with NASM and SQLite's TCL
  suite have never been run.
- C++ for this target is untested.

## Design notes

- **OS against CPU.** `X86(c)` stays "the x86-64 CPU"; a new `WIN64(c)` (and
  `ELF(c)` where a Linux assumption is really the object format) picks the OS
  branch.  What is shared by Darwin and Windows on x86-64 later moves with
  it.  The directory is `src/platform/win/`.
- **One ABI interface, two classifiers.** The walker and VIR ask the same
  questions (where does argument N go, how is this type returned, what is
  callee-saved, how much outgoing space); `sysv_abi`/`ms_abi` on a function
  type select the classifier per call, so both must be compiled in for every
  x86-64 OS.
- **Unwinding is by decoding.** Windows unwind version 1 finds epilogues by
  disassembling at the fault address.  The record optimizer and VIR's
  shrink-wrapping must not put anything but the canonical instructions
  between the stack restore and the `ret`; `arch/x64/codegen/tail.cpp` and the
  frame code get a Windows mode, and a checker has to decode
  every epilogue.
- **LLP64 in the front end.** Every place that assumes
  `sizeof(long) == sizeof(void *)` outside `CC_ILP32` has to be found: grep
  for the `long` type used as `size_t`/`intptr_t`, then the layout and sema
  harnesses on the sysroot's headers.  This is the step most likely to touch
  shared code.
- **`long double` printing.** UCRT's `printf` takes `long double` as
  `double`; mingw-w64's own `__mingw_printf` handles the 80-bit type
  (`__USE_MINGW_ANSI_STDIO`).  The test runtime must select the same one on
  both sides.

## As built

### WIN1 (2026-11-13): front end done

- **Target.** `PP_WIN64` (`--target=x86_64-w64-mingw32`, `x86_64-w64-windows-gnu`,
  `x86_64-pc-windows-gnu`; `*-windows-msvc` is an error).  `pp::target_is_x86_64(t)`,
  `X86(c)` and `CC_X86_64(c)` mean the CPU (builtins, target attributes, x87,
  feature macros, the x86 code generator); `WIN64(c)` (codegen), `CC_WIN64(c)`,
  `CC_LLP64(c)`, `CC_LONG32(c)` the OS and data model.  The driver sets
  `target_x64` and `target_win64`; no PIE and no DWARF CFI by default.
- **Clang's data** from `src/tools/gen-win64data.sh` (clang 23.1.6, the
  llvm-mingw headers as query candidates): `include/frontend/pp/predef-data-win64.h`
  (predefines, `-dD` order) ;
  the `__has_*` answers are in `frontend/pp/feature-answers.h` and
  `include/frontend/attribute-names.h`.
  The driver's deltas for Windows: `__PIC__ 2` always (no `-fpic`/`-fpie`
  macros), no `_REENTRANT` (`-pthread`), no `__GCC_HAVE_DWARF2_CFI_ASM`, no
  `-fshort-wchar` change, strict modes drop `WIN32 WIN64 WINNT`, C23's `%b`
  formats with `ll`, `-municode` as clang's driver `-DUNICODE` (first on the
  command line).  `-march`/`-m` feature macros as for x86-64 Linux.
- **LLP64.** `long` 4 bytes; `size_t`/`ptrdiff_t` (`c->t_size`, `c->t_ptrdiff`)
  `unsigned long long`/`long long`; `wchar_t` `unsigned short` (cc's
  `short_wchar`); `__builtin_va_list` `char *`; integer literal types and
  `mode(DI/word/pointer)` with a 32-bit `long` (`CC_I64`, `CC_INTPTR`).  Shared
  code that took `long` as the pointer-sized type now takes `c->t_ptrdiff` /
  `c->t_size` (pointer arithmetic indices, array subscripts, VLA bounds,
  library signatures `z`/`Y`).  The code generator's own `prim(TY_ULONG)` as a
  pointer-sized type is for WIN2/WIN3.
- **Attributes.** `ms_abi`/`sysv_abi` on the function type (`ctype.ext`:
  `CC_FNABI_MS`/`CC_FNABI_SYSV` for the convention that is not the target's
  own; part of type compatibility; inherited by a redeclaration without one,
  clang's error for one added later; `cc_func_abi(c, t)`).  `dllimport`/
  `dllexport` in `attrs.dll` (`CC_DLLIMPORT`/`CC_DLLEXPORT`): a dllimport
  variable without initializer is an extern declaration, clang's errors for
  dllimport data definitions, non-inline function definitions and static.
  `cdecl stdcall fastcall thiscall vectorcall regcall pascal` accepted and
  ignored with clang's warnings (Windows: only `pascal` warns).  Where clang
  does not know them for the target (dllimport on Linux, ms_abi on arm64):
  "unknown attribute" as before.  `__builtin_ms_va_list` (`char *`, every
  x86-64 OS; on Linux declared where first named, so other TUs keep their
  symbol numbers) and `__builtin_ms_va_start/end/copy` (the `BI_VA_*` nodes;
  `cc_valist_is_ms(c, type)` tells the kinds apart); `__builtin_ia32_sfence/
  lfence/mfence` as a full barrier (MinGW-w64's `intrin-impl.h`).
- **Bit-fields.** clang's `isMsStruct`: `ms_struct`, `#pragma ms_struct on` or
  `-mms-bitfields` (Windows' default, `-mno-ms-bitfields`), unless
  `gcc_struct` (`RF_GCC_STRUCT`); both on one record is clang's error.
- **Search paths** as clang's MinGW toolchain: the resource headers, then
  `SYSROOT/x86_64-w64-mingw32/include`, `.../usr/include` if it exists,
  `SYSROOT/include` (`--sysroot`).
- **Shared fixes found on these headers:** lazy bodies under `#pragma pack`
  (MinGW-w64's headers are all inside one: the bodies keep the pack value of
  their definition, so unused intrinsics are not parsed); a typedef name of an
  unnamed record as a member declares nothing without -fms-extensions (clang);
  layout claims skip the x86 header builtins clang does not let be named
  (`_mm_sfence`, `__rdtsc`, ...); the pp fixes of the previous commit
  (`#pragma message` text, spliced `-dM` strings, `-dD` undefs, include-guard
  knowledge for `-H`/markers, `#pragma GCC system_header` markers).
### WIN2 (2026-11-14): calling convention done, both code generators

- **One interface, two classifiers.** The walker sets `e->msabi` from
  `cc_func_abi` right before every `LO(classify/call/params/va_*)` (`em_abi`
  in `walk/walk.cppm`; argument evaluation may make other calls in between), so
  `ms_abi` on Linux and `sysv_abi` on Windows choose per call and per
  function.  `arch/x64/codegen/abi.cpp` stays System V's and dispatches to
  `abi-win64.cpp` (`x64w_*`); the result tail is shared (`x64_call_park`,
  `x64_call_value`, `x64_call_xmms`).
- **Microsoft's rules, each checked against clang -S:** positions in
  rcx/rdx/r8/r9 or xmm0-3, the rest at `16 + 8p`, 32 bytes of shadow space at
  every call; records of 1/2/4/8 bytes as integers, all others (empty ones,
  `long double`, `__int128`, `__float128`, `_BitInt(65..)`, vectors) by
  reference to the caller's copy, which the callee uses in place
  (`LO(byref)`: the walker treats the slot as holding the address, as for a
  VLA); `__int128` and vectors returned in xmm0 (a short vector stored and
  loaded no wider than it is; one-lane vectors as their element, as LLVM),
  32/64-byte vectors split in 16-byte halves by reference, each its own
  position, returned in xmm0.. (LLVM without AVX); other records, `long
  double`, `__float128` through the hidden pointer in rcx; `ms_abi` off
  Windows returns `long double` in st(0), and `sysv_abi` on Windows returns it
  through the hidden pointer (clang).  Varargs: a float in both registers; the
  callee homes rcx..r9; `va_list` a `char *`, by-reference types read as a
  pointer; `__builtin_ms_va_list` on Linux.  The runtime helpers (`__divti3`,
  `__addtf3`, `__fixdfti`, ...) through the same convention
  (`x64w_helper`); `__bf16` to `float` inline (MinGW's compiler-rt takes
  `__extendbfsf2`'s argument in an integer register).  A declared `alloca` is
  the builtin on Windows; `main` calls `__main` first.
- **Callee-saved** rbx rbp rdi rsi r12-r15 xmm6-xmm15: print.cpp saves what the
  body writes (WIN3); a call to a Microsoft callee is marked (`rec.sh`) so
  rsi/rdi/xmm6-15 are not counted as clobbered; the direct emitter's pushes of
  live temporaries leave rsi/rdi out for such calls.  Tail calls only between
  functions of the same convention, not through `__imp_`/`.refptr.`.
- **VIR** (`arch/x64/vir/`): `vx_arg` by position on Windows, shadow space,
  a variadic call's floats copied to the integer registers, calls clobber
  rax rcx rdx r8-r11 xmm0-5, rsi/rdi and xmm6-13 allocatable as callee-saved,
  always a frame pointer; `main`'s `__main` call built in VIR; a convention
  other than the target's falls back (`x64_calling_convention`).  Lowered over
  the suites: 17375 of 18820 functions (x86-64 Linux: 17362 of 18834), the
  rest the same reasons as on Linux (records, variadic definitions, asm).
- **Front end fixes found here:** `ms_abi`/`sysv_abi` on a parameter's
  function pointer (`int (OTHER *f)(...)`) reach the function type
  (`declarator.cpp`); `ms_struct` (MinGW's default) aligns a builtin scalar
  field to its size whatever a typedef says, not enums (clang's
  `IsMsStruct` rule; `record-layout.cpp`).
### WIN3 (2026-11-14): frames and -S done

- **The Windows frame** (print.cpp, for Windows and for `ms_abi` functions):
  `push rbp`; one `sub` for a save area of the callee-saved registers the body
  writes (scanned from the final records, asm texts' register names and asm
  clobbers, calls by their callee's convention); `movaps`/`movq` saves with
  `.seh_savexmm`/`.seh_savereg`; `lea S(%rsp), %rbp` with `.seh_setframe %rbp,
  S` (S <= 224 < 240); `.seh_endprologue`; then in the body the realignment
  (r12) and the locals (`___chkstk_ms` for a page or more).  Locals sit below
  the area (the printer rebases negative rbp offsets; asm texts carry a marker
  for it).  Epilogue: the restores, then `leaq 0(%rbp), %rsp; popq %rbp`
  between `.seh_startepilogue`/`.seh_endepilogue`, `retq` or the tail `jmp`;
  `nop` after a call right before it.  Leaf functions without saves keep no
  frame and no unwind data.  `__builtin_frame_address(0)` is the establisher
  frame (rbp less the area, as clang), which MinGW's unwinding setjmp needs.
  alloca/VLA probe with `___chkstk_ms` (`X_PROBE`).  Jump tables in `.rdata`
  after the function (code only in `.text`).
- **COFF text:** `.def/.scl 2|3/.type 32/.endef` per function, no
  `.type/.size/.note.GNU-stack`; `.data .bss .rdata,"dr" .tls$,"dw"`, a named
  section `"xr"/"dr"/"dw"`; -ffunction-/-fdata-sections as `one_only`
  COMDATs; `.ctors/.dtors` (`.ctors.NNNNN` for a priority); extern data
  through `.refptr.NAME` (discard COMDATs in the tail, exactly for
  non-hidden extern variables not defined here and weak undefined symbols),
  dllimport through `__imp_NAME` (`callq *__imp_f(%rip)`); native TLS
  (`_tls_index`, `%gs:88`, `NAME@SECREL32`); no PIC/GOT; -g: `"dr"` DWARF
  sections and `.secrel32` (enough for clang's assembler; WIN6).
### WIN4, WIN5 (2026-11-13): the standalone assembler done (integrated 2026-11-14; `v++ -c`: below)

`vasm --target=x86_64-w64-mingw32 x.s -o x.o` writes the COFF object clang
-c writes, byte for byte.  Nothing from LLVM: `src/platform/win/coff.cpp` (the
writer: section numbers with associative COMDAT last, section-definition
records with MC's JamCRC from 0, COMDAT symbols after their section,
registration-order symbols, weak externals with `.weak.NAME.default.UNIQUE`,
`.file` records, a tail-merged string table, ADDR64 ADDR32 ADDR32NB REL32
SECREL SECTION, the >= 0xffff relocation-count record, time stamp 0),
`src/platform/win/unwind.cpp` (UNWIND_INFO version 1 at `.seh_endproc` or
`.seh_handlerdata`, `.pdata` at the end; `.xdata$NAME`/`.pdata$NAME`
select-any COMDAT for a `.text$NAME` COMDAT section, as MinGW has no
associative COMDAT; a pair of its own for any other section) and
`src/as/coff-directives.cpp` (`.def/.scl/.type/.endef`, `.section` flags
`a b d n D r s w x y i` with `discard one_only same_size same_contents
associative largest newest` and `,unique,N`, `.linkonce`, `.secrel32`,
`.secidx`, `.rva`, `.symidx`, `.weak`/`.weak_anti_dep` as weak externals,
`.file "x"`, `.seh_proc endproc pushreg stackalloc setframe savereg savexmm
pushframe endprologue startepilogue endepilogue handler handlerdata
unwindversion endfunclet unwindv2start`), plus `@IMGREL`/`@SECREL32`, `@` in
names (`@feat.00`), `.comm` with a log2 alignment and MinGW's `-aligncomm`
in `.drectve`, `.cfi_*` as MC's COFF `.eh_frame` (absolute 8-byte FDE
addresses, data alignment -4), and MC's rule that pc-relative references to
a function (`.type 32`) keep their relocation (also for jump relaxation).
ELF-only directives (`.size .hidden .local .ident .previous .subsection
.symver .weakref .rodata ...`) are errors at the same lines as MC's.

Two fixes in shared code came out of the corpus: x86 jump relaxation now
follows MC's relaxOnce (a backward jump sees the live layout, a forward one
the previous pass's for both ends), and the CFA offset of x86-64 CFI starts at
the CIE's 8 (`.cfi_adjust_cfa_offset` first was off by 8 on ELF too).

### WIN5 (2026-11-14): `v++ -c` for the target, the driver's link, own toolchain end to end

- **`-c`.** The code generator's object path selects COFF for the target
  (`codegen_object_target_set` in `codegen/unit-emit.cpp`; the driver's
  `.s`/`.S` path in `vroom/compile.cpp`).  Records are encoded directly, as for
  x86-64 ELF; the text items (`.def` records, sections and COMDAT, the
  `.seh_*` frame, jump tables in `.rdata`, data objects and strings) go to the
  TU's own assembler in place, which writes them through WIN4/WIN5's COFF
  directives and `coff_seh_*`.  Not done: emitting those through the
  `coff_*` calls without text; the ELF path has the same split.
- **The driver links.** `vroom/toolchain-mingw.cpp`: without `-c/-S/-E` a Windows
  command line compiles each source and links with vlink and the line clang's
  MinGW toolchain gives ld.lld (checked with `clang -###` for the default,
  `-shared`, `-static`, `-mwindows`, `-mconsole`, `-municode`, `-mthreads`,
  `-pthread`, `-s`, `-nostdlib`, `-nodefaultlibs`, `-nostartfiles`, `-L/-l`,
  `-Wl,`, `-Xlinker`), with `libvccrt.a` in place of compiler-rt and never
  libgcc or libunwind; `-v` prints it.  `libvccrt.a` is `VCC_VCCRT` or
  `vccrt/libvccrt.a` beside the program (`make -C src vccrt`).  v++ spawns
  the vlink beside it; vccd runs `ld_main` in process and takes Windows
  `-c/-S` as its own compile (the shim `vcc --target=x86_64-w64-mingw32 x.cpp
  -o x.exe` works against a private vccd; not in a harness yet).
- **libvccrt.a is built by vcc**: `runtime/build.sh` defaults to `v++
  --target=x86_64-w64-mingw32` (stack-probe.S through vcc's assembler) and
  `var`, so the library needs no LLVM tool.
- **`vcc-win64.py --own`, now the default** (`--clang-as` the former one):
  v++ -c for the test and the test runtime, vcc's driver links, PATH an empty
  directory on vcc's side; `fail foreign` if the vlink line names
  compiler-rt, libgcc, libunwind, clang's `lib/` or an LLVM tool, or the
  link map has an input that is not ours, the sysroot's CRT files and archive
  members, or libvccrt.a's members.
- **Tests:** float128 and asm_flag_out and 17 of the 20 LP64-excluded
  `src/test/vcc` tests moved to `long long` (mechanically; their -S for x86-64
  and aarch64 Linux, with and without VIR, is unchanged but for format and
  assert strings); asm_clobber_all, asm_imm_knownbits and bit_cast stay
  excluded with their real reasons.

### WIN6 (2026-11-14): debug information and the rest of the flags

What clang does for the target, checked here first: `-g` is DWARF 4 (cc1as
gets `-dwarf-version=4`, also for a `.s` without `-g`); `-gdwarf-2..5` are
honoured, and a `.file 0` in the text makes MC write version 5; no
`.debug_frame` and no `.cfi_*` (unwinding stays SEH); `.debug_*` are `"dr"`
sections referenced with `IMAGE_REL_AMD64_SECREL`; clang also adds a
CodeView `.debug$S` (S_OBJNAME, S_COMPILE3), which nothing reads for MinGW.

- **Assembler.** The line table in the version clang -c writes:
  `as_dwarf_version_set` (vasm `-gdwarf-N`, the driver's `-gdwarf-N`) else 4
  for COFF and 5 otherwise, `.file 0` making it 5.  Version 4 (and 2/3,
  which lack `max_ops_per_inst`): no file 0, MC's directory list without the
  compilation directory, names in `.debug_line`.  COFF: `.debug_line` and
  `.debug_line_str` are created after `.pdata` and `.llvm_addrsig` when the
  text did not declare them (`coff_section_late`, as MC's streamer), version
  5's string offsets are SECREL.  With `-g` (vasm `-g`, `vcc -g -c x.s`) the
  table knows the compilation directory as cc1as's does, and a source
  without `.file N` gets MC's debug information for assembler sources
  (GenDwarfForAssembly): a row per instruction (the outermost macro/`.rept`
  line, cpp markers, one-byte x86 prefixes as their own instruction), a
  DW_TAG_label per label, `.debug_info`/`.debug_abbrev`/`.debug_aranges` and
  `.debug_ranges`/`.debug_rnglists` over the sections with instructions,
  MD5 of the source for version 5, the main file named without the
  compilation directory; vasm `-dwarf-debug-producer` (vcc: "vcc").  COFF
  writer fix found here: a relocation against a temporary that is a
  section's COMDAT symbol names that symbol (MC; vcc's `-fdata-sections`
  compound literals).
- **Compiler `-g`.** The same content as for Linux (one compile unit, line
  rows per statement) in DWARF 4 for Windows: `.file 1 "dir" "main"` and the
  other files one more (clang's naming: relative to the compilation
  directory), a version 4 unit header (below 4: the line table offset as
  data4, the high pc an address); `-gdwarf-N` on every target
  (`cc_options.dbg_version`; Linux's default output is unchanged).  COFF:
  when a function is outside `.text` (`-ffunction-sections`, a section
  attribute) the unit gets DW_AT_ranges, one range per function
  (`.debug_ranges`, version 5 `.debug_rnglists`), so symbolizers find it.
  `-g` does not change `.text`; `-g1/-g2/-g3/-gline-tables-only` give the
  same tables, `-g0` none, as on Linux.
- **Linker.** vlink-PE already carried `.debug_*` as lld does (long names
  in the string table, discardable, SECREL/SECTION applied; `-s`,
  `--strip-all`, `--strip-debug`): now tested with clang's and vcc's `-g`
  objects.
- **Flags.** `-fno-asynchronous-unwind-tables` without `-funwind-tables`
  drops the `.seh_*` directives (no `.pdata`/`.xdata`) and the nop before an
  epilogue after a call, as clang; the frame and `___chkstk_ms` stay.
  `-fstack-protector*`: `__stack_chk_guard` through
  `.refptr.__stack_chk_guard` (was direct) and the driver links
  `-lssp_nonshared -lssp` from the sysroot when any such flag is given
  (clang's MinGW toolchain; never compiler-rt).  `-ffunction-sections`/
  `-fdata-sections` give clang's `.text$NAME` `one_only` sections (clang
  adds `,unique,N`); `-fPIC/-fpic/-fPIE/-fpie/-fno-pic` change nothing in
  either compiler's `-S`.  `-municode/-mwindows/-mconsole/-mthreads`: the
  link line equals clang's.
- **Tests.** `vas-obj.py` assembles every case with `-g` too, `win64-dwarf4.s`
  and `win64-dwarf5.s`; `vas-corpus.py -g [--as-g]`; `vcc-dwarf.py --target
  x86_64-w64-mingw32|x86_64-linux-gnu --gflag= --cflags=` (COFF `.text`
  sections, and vasm of `-S` = `-c`); `VCC_CFLAGS=-g vcc-win64.py`
  (`llvm-dwarfdump --verify` of every linked image, llvm-symbolizer at every
  function vcc defined gives it and a line); `vlink-pe.py` 15 new cases;
  `vcc-driver.py` 27 link rows and 31 code-generation rows; `src/test/win64`
  `stack_protector`, `municode`, `subsystem` (`-mwindows`: the optional
  header says GUI, gdi32 linked), `mthreads` (a thread key destructor runs),
  `no_unwind_tables` (RtlLookupFunctionEntry finds none); `vcc-win64.py`
  passes a test's driver link flags to both links and skips the SEH checker
  where unwind tables are off.

Debugger under Wine: winedbg 11 reads the DWARF of vcc's image (module
"Dwarf-4") and shows file:line for the CRT's frames, but names vcc's frames
only `crash+0x1491`: it names functions from DW_TAG_subprogram, which vcc
writes on no target (#2183).  clang+lld's image gets names
(`leaf+0x17(x=0x3)`) but no file:line for its own frames either.  So the
check is llvm-symbolizer on the image: for the same program, vcc's and
clang's builds give the same function and file:line (`crash.cpp:8` at the
fault, the callers' lines).

### WIN7 (2026-11-13): vlink writes PE, byte-identical to lld for clang's objects (integrated 2026-11-14)

`src/platform/win/pe-linker.cpp` (one TU like `ld/ld.cpp`, #including
`pe-options.cpp`, `pe-input.cpp`, `pe-resolve.cpp`, `pe-export.cpp`,
`pe-layout.cpp`, `pe-write.cpp`; model in `pe-linker-internal.h`, COFF/PE
constants in `pe-definitions.h`, to be shared with WIN5's `coff.cpp`):
`ld_main` hands a link to it when the first input is a COFF x86-64 object
or the line has `-m i386pep`.  It takes the GNU ld command line that clang
passes to `ld.lld` for MinGW and reproduces lld-link's MinGW mode:

- **input**: COFF objects (COMDAT with every selection and lld's MinGW
  merging of any/largest and any/same-size, associative sections and the
  implicit `.pdata$F`/`.xdata$F` association, weak externals, COMMON with
  `-aligncomm`, `.drectve` exports/includes/alternate names, long section
  names, relocation-count overflow), `ar` archives with the GNU or the
  Microsoft symbol table, short import records and GNU dlltool-style
  `.idata$N` objects, `.def` files; files read in lld's FIFO order (an
  archive member is queued by the reference that needs it), a file named
  twice read once, `crtend.o` moved last;
- **resolution**: entry point (`mainCRTStartup`/`WinMainCRTStartup`/
  `DllMainCRTStartup`), `__ImageBase`, the `__guard_*` absolutes
  (`__guard_flags` = 0x100 when an object has `@feat.00` bit 11),
  `__CTOR_LIST__`/`__DTOR_LIST__`, `__RUNTIME_PSEUDO_RELOC_LIST__`,
  alternate names, `_load_config_used`, MinGW auto-import (`__imp_` loads,
  `.refptr.` replacement, pseudo relocations), `__imp_` of local symbols,
  undefined symbols reported as lld does, `--gc-sections` (COMDAT and
  associative aware), MinGW auto-export for DLLs;
- **output**: lld's partial sections (sorted by name, `$` suffix of MinGW
  COMDATs stripped, `.CRT` sorted), output sections in link.exe's order with
  `.idata .xdata .CRT .ctors .dtors .00cfg .edata` merged into `.rdata` and
  `.bss` into `.data`, synthetic `.idata` and import thunks, `.edata` and
  `--out-implib` (byte-identical to lld's), `.buildid` with the XXH3 build
  id, base relocations, sorted `.pdata`, the TLS directory and its alignment,
  the load config directory, the COFF symbol table and string table (lld's
  StringTableBuilder order), `SOURCE_DATE_EPOCH`/`--no-insert-timestamp`.

### WIN7R (2026-11-14): vcc's runtime library; programs link without compiler-rt (integrated 2026-11-14)

`src/runtime/` (internal header `runtime-internal.h`, 12 C files and
`stack-probe.S`, about 1900 lines) builds `libvccrt.a` with
`src/runtime/build.sh` (`make -C src vccrt`; CC and AR are parameters,
today clang for the target and vcc's `var`).  Written from the helpers'
specifications, no compiler-rt or libgcc source; compiler-rt is only the
oracle in `vccrt-test.py`.

Which helpers, from data (`vccrt-test.py needs`): 70.  The test objects
(clang, -O0 and -O2, the 2012 reference-ok tests) need 41 of them (36 at
-O2; -O0 adds `__modti3 __umodti3 __muldc3 __trunctfsf2 __trunctfxf2`):
`___chkstk_ms` in 85 objects; `__int128` division in `pr84748`,
`bitint_runtime`; `__float128` arithmetic, comparisons and conversions in
`float128`; x87 <-> `__int128` in `ldouble_int128`; `_Float16`/`__bf16`
narrowings; `__divsc3 __divdc3 __divxc3 __muldc3`.  The CRT needs
`___chkstk_ms` (libmingw32 pseudo-reloc, libmingwex) and `__mulsc3
__muldc3 __mulxc3 __divsc3 __divdc3 __divxc3` (libmingwex's cpow*/ctan*);
vcc's code generator names the rest (`__ashlti3 __lshrti3 __ashrti3`, the
sf/df `__int128` conversions, the remaining tf conversions, `__trunctfhf2
__trunctfbf2 __truncxfbf2 __truncxfhf2 __extendbfsf2`, `__divtc3`,
`__powisf2 __powidf2 __powixf2 __powitf2`).  `__multc3` is added (clang
calls it for `_Complex __float128` `*`).  Nothing else from the builtins
archive is reachable: no atomics, `__multi3`, `__popcount*` or `__bswap*`
(clang and vcc inline them for x86-64).

ABI, checked with `clang -S` for the target: every helper is called with
the C ABI of its C prototype (`__int128`, `long double` and `__float128`
arguments by reference, `__int128` returned in xmm0, `long double`,
`__float128` and `_Complex double` and wider returned through a hidden
pointer, `_Float16`/`__bf16` in xmm0), so the C definitions match;
`___chkstk_ms` keeps every register (rax included) and touches each page
from the caller's rsp down to rsp - rax, in order.

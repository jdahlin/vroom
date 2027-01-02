# src: the toolchain

The sources of `v++`, `vasm`, `vlink` and their tools, built with CMake and Ninja (`CMakePresets.json`; tree `build/linux/src/`):

```bash
cd src && cmake --preset vcc && cmake --build --preset vcc
```

Presets, options and tests: [doc/BUILDING.md](../doc/BUILDING.md).

The layout follows PostgreSQL's: generic code in the component directories, code for one target CPU in `arch/<cpu>/<component>/`, for one target OS in `platform/<os>/`.

| Path | What |
|---|---|
| [frontend/](frontend/) | lexer, preprocessor, C and C++ front ends |
| [codegen/](codegen/) | code generation: the C walker, what C++ builds with (`gen/`), the VIR builder |
| [vir/](vir/) | VIR, the SSA IR every optimization level goes through |
| [arch/](arch/) | per-CPU assembler, lowering, linker parts |
| [as/](as/) | GNU as syntax |
| [obj/](obj/) | in-memory object and layout |
| [ld/](ld/) | the linker |
| [platform/](platform/) | ELF, Mach-O, COFF/PE |
| [vroom/](vroom/) | the toolchain as a library: typed jobs in place of command lines |
| [command/](command/) | the front ends of the library: clang's and GNU ld's command lines (cl's is a stub) |
| [diag/](diag/) | diagnostics |
| [common/](common/) | shared data structures |
| [port/](port/) | host-dependent code |
| [include/](include/) | headers shared between modules |
| [headers/](headers/) | vcc's own compiler headers |
| [runtime/](runtime/) | run-time support library for Windows x64 |
| [bin/](bin/) | each program's `main` |
| [tools/](tools/) | generators of checked-in source |
| [scripts/](scripts/) | harnesses, benchmarks and build environments |
| [test/](test/) | test inputs |
| [third_party/](third_party/) | vendored data the build reads |

## File map

- `include/`: the headers another module includes, at the path of the
  module (`include/common/region.h`, `include/frontend/pp/pp.h`,
  `include/arch/a64/a64.h`); code in `src/` includes
  them by that name with `-Isrc/include`.  A header only its own module uses
  stays next to its files, and a module's files include each other by
  relative path.
- `common/`: the shared library, portable C (headers in `include/common/`;
  `include/common/common.h` is its overview and invariants; unit tests in
  `test/common/`, `vtest --tests -R unit-common`).  One failure path (`fail.h`:
  `vjob_fail`, `vout_of_memory`, `VBUG`); how a layer without a diagnostic
  engine says something to a caller (`message.h`); regions over reserved
  address space (`region.h`), arenas (`block-arena.h`), the byte buffer
  `vbuffer` (`buffer.h`) and the emitter's text buffer
  (`text-buffer.h`), growable arrays (`vector.h`; `owned-array.h`, checked and by typed indexes; `stable-array.h`, whose
  elements never move), tail-merged string tables
  (`string-table.h`: ELF, COFF and PE), the hash tables
  (`hash-table.h`, the only ones) and the hashes (`hash.h`), `bytes.h`,
  `leb128.h`, `record-stream.h` (records as bytes, one description for both directions), `utf8.h`, `format.h`, the operations of constant folding
  (`constant-arithmetic.h`, over `softfloat.h`), the ar archive reader (`archive-reader.cpp`), zlib's format (`inflate.cpp`), digests (`digest-xxh3.cpp`, `digest-blake3.cpp`,
  `digest-sha256.cpp`), C++ names from their mangling (`itanium-demangle.cpp`), binary128 and x87 soft float (`softfloat.h`),
  `bigint.h`, scoped resources through `cleanup` (`scoped-cleanup.h`:
  `AutoFree`, `ScopeExit`; not across a longjmp), attributes
  (`attributes.h`: VUSE, VNONNULL) and overflow-checked bounds for sizes
  read from input files (`checked-arithmetic.h`).  `common_SRC` in the
  CMakeLists.txt; every tool links it.
- `port/`: what depends on the host (headers in `include/port/`; `port_SRC`,
  linked by every tool): address space mapped where touched (`reserve.h`:
  on Linux a SIGSEGV handler maps chunks, doubling, so `ulimit -v` counts
  only what a job touches; a buffer a system call reads into or writes
  from goes through `vaddress_touch`; under gdb `handle SIGSEGV nostop
  noprint pass`), job regions kept from one job
  to the next (`job-regions.h`), file mapping, reading and writing (`file.h`), clocks
  (`clock.h`), `std::thread`'s interface without a C++ library (`thread.h`;
  test `src/test/port/thread-test.cpp`), thread counters (`performance-counters.h`) and a job's by phase
  (`phase-times.h`), the stack guard
  (`stack-guard.h`), locks (`sync.h`: `Lock`, `VLOCK`), the identifier table
  (`intern.h`), response files (`response-files.h`), what a failure prints
  and unlocks (`failure.cpp`), CRC32C (`crc32c.h`), `-march=native` on x86
  (`x86native.h`), the shared thread pool and CPU budget (`task.h`,
  `vtask_*`: parallel-for, jobs, blocking regions;
  `-j`), Apple PMU counters
  (`darwin/pmc.cpp`).
- `headers/`: vcc's own `<arm_neon.h>`, `<arm_acle.h>`, `<arm_sve.h>`,
  `<stdatomic.h>`, the compiled program's resource headers (`VCC_INCDIR`);
  `freestanding/` (`float.h`, `stdbool.h`, `stdalign.h`, `stdnoreturn.h`,
  `iso646.h`, `stdckdint.h`, `stdatomic.h`) and `x86/` (only what MinGW-w64's
  `windows.h` and `malloc.h` reach: `x86intrin.h`, `emmintrin.h`,
  `xmmintrin.h`, `mm_malloc.h`) are Windows x64's compiler headers in place
  of clang's resource directory (`-resource-dir=DIR` selects clang's).
- `diag/`: the diagnostics engine (`include/diag/diag.h`: records, text styles, JSON,
  SARIF, HTML; ids in `diagnostic-ids.h`), below the preprocessor, which tells it
  what a location is (`diag::SourceMap`).
- `frontend/`: the language side, from bytes to a typed AST
  (`cplusplus/` is C++, `c/` is C, `rust/` a first subset of Rust: `doc/PLAN-rust.md`).
  - `lex/`: SIMD lexer and token cache (`bin/lextest/` drives it).
  - `pp/`: preprocessor (pull model, clang-exact expansion), its generated
    tables (`predef-data*.h` via `tools/gen-ppdata.sh`) and the
    include-directory cache.
  - `c/`: parser + sema (GNU C11, clang's layout and constant rules).  Objective-C would go
    next to it.
- `codegen/`: code generator (AST, walker, VIR, machine records): the shared part, state
  and types (`internal.cppm`), the work queue and threads (`unit-emit.cpp`), data
  objects, the prepass; the arm64 part is `arch/a64/codegen/`.
- `as/`: GNU as syntax (`as.cpp`: statements, directives, macros,
  conditionals, expressions; internal header `internal.cppm`; one module with
  `arch/<cpu>/as/parse.cpp`, `as_SRC`).
- `obj/`: the in-memory object (`obj.h`: sections, frags, symbols, fixups)
  and its layout; with `arch/<cpu>/obj/fixup.cpp` and `platform/linux/elf.cpp`
  one module (`obj_SRC`, a C++ module: `obj.cppm`, and `internal.cppm` for its own files).
- `vir/inline.cpp` (`include/vir/inline.h`): inlining on VIR, today of the
  directly built C++ functions (doc/PLAN-vir-inline.md).
- `vir/`: VIR, the SSA IR every level goes through (doc/SPEC-vir.md; one module `vir_SRC`): `vir.h` the public format
  (instruction, block, slot, function, the opcode table `opcode-table.cpp` that the
  printer, parser and verifier all read), `vir.cpp` the thread's reservations
  and construction (hash-consed constants, `extra` lists), `vir_cfg_build`,
  `vir_dominators_build`, `vir_uses_count`, `vir_canon`, and the unit tables of the text form;
  `print.cpp`, `parse.cpp` (arbitrary bytes fail as `file:line:col`, never crash), `interpret.cpp` (the interpreter, `include/vir/interpret.h`)
  and `verify.cpp` (every rule of SPEC section 12); `vir-internal.h` is internal.
  Passes on VIR: `include/vir/pass.h` (interface, registry, `vir_pass_run`'s check of
  `keeps`), `pass-list.cpp` (the registry), `compact.cpp` (`vir_function_compact`), `include/vir/target-traits.h` (the facts and costs of a target that a pass asks for; it never asks which target it is), `alias.cpp` (which accesses touch which bytes and which slots escape, `include/vir/alias.h`), `proven-value.cpp` (the number that a value always is, for an operand of inline assembly), `known-bits.cpp` (known bits of
  integer values), `edit.cpp` (the editing layer, `include/vir/edit.h`: rebuilt blocks
  appended, a replacement map, then canon), one pass per file in `pass/`
  ([OPTIMIZATION.md](../doc/OPTIMIZATION.md), "The passes", says what each does and when it runs).  Shared
  there: `accessed-bytes.h` (`merge-stores`, `pair-stores`, `wide-stores`), `halves.h` (`promote`,
  `lane-moves`), `block-order.cpp` and `trivial-parameters.cpp`
  (`thread-branches`, `condition-merge`, if-conversion).  `simplify/` is the simplifier, which asks the compiler through
  `vir::SimplifyHost`.  `virtest --passes` runs them.
  Depends on nothing in `frontend/`, `codegen/` or `arch/`.
  `bin/virtest/` is the tool
  (`virtest FILE`; `--no-verify`, `--bless`, `--selftest` for the builder API and, in `edit-test.cpp`, the editing layer).
  Tests: `test/vir/` (`bad/RULE-name.vir`, `canon/`, `dom/`).
- `ld/`: the linker `vlink` (`ld.cpp` includes its parts, files by topic
  sharing `internal.cppm`, as one TU, a split module like `as`; `ld_SRC`,
  main in `bin/vlink/`) and `vobjcopy`/`vnm`;
  `dso.cpp` reads x86-64 shared objects and GNU input scripts;
  `dynamic-executable.cpp` emits PLT/GOT, versions and default executable layout.
- `vroom/`: a compile, a link or an archive from a typed request: where a system's
  parts are (`toolchain-*.cpp`), which jobs a command is (`plan.cpp`), and each job
  (`compile.cpp`, `link.cpp`, `archive.cpp`).
- `command/`: a command line to such a request (`clang.cpp` and its option tables,
  `gnu-linker.cpp`), the answers to its questions, and messages as text.
- `bin/<prog>/`: one directory per program's main: `v++/` (the compiler), `vasm/`, `lextest/` (with `lexpmc.sh`), `virtest/`,
  `viralloc/`, `vtest/` (the test runner, doc/TESTING.md).
- `arch/a64/`: arm64: instructions in GNU as syntax (`as/parse.cpp`:
  registers, `.req`, operands, literal pools), the encoder (`as/enc.cpp`, the SVE
  forms in `as/sve.cpp`, what the two share in `as/enc-internal.h`;
  `include/arch/a64/a64.h`), system registers (`a64sysreg.h`),
  relocation types (`include/arch/a64/reloc.h`), fixups (`obj/fixup.cpp`: in place or a
  relocation, as LLVM MC), the linker's relocation scan, relocation
  application and range-extension thunks (`ld/*.cpp`, parts of the
  linker's module);
  `codegen/`: instruction records and register names (`instruction.h`, `a64-internal.h`,
  included by `codegen/internal.cppm`), the calling conventions (`abi.cpp`:
  AAPCS64 and Apple's), inline asm, the record optimizer (`opt.cpp`), the
  printer (`print.cpp`) and the encoder of records (`obj.cpp`).  It is compiled
  in the `codegen` module (`codegen_SRC`).
- `codegen/walk/` and `codegen/rec/`: the shared AST walker (`walk.cppm`: folding,
  frame slots, labels, the call sequence; it calls a CPU only through
  `LO()`) and the machine records with their per-CPU op table (`record.h`),
   `arch/x64/codegen/`: x86-64's lowering
  (`x64.cppm`, `lower.cpp`), two-address pass and AT&T printer (`print.cpp`;
  also the Windows frame and its `.seh_*`), calls by System V's rules
  (`abi.cpp`) and Microsoft's (`abi-win64.cpp`, chosen per call by `e->msabi`).
  Both CPUs go through the walker and VIR.
  `lane-operations.cpp` and `lane-shuffles.cpp` (`include/codegen/lane-operations.h`):
  operators, conversions and shuffles of vector types of any width in whole registers, for
  the front ends that build VIR through `gen.h`; what they plan no instruction for the
  caller does lane by lane.
  `codegen/gen/wide-values.cpp` (`include/codegen/wide-values.h`): `__int128`, x87's `long double`, binary128 and the
  halves as objects, their operators, conversions and run-time calls, for those front ends too.
  `codegen/gen/atomic-code.cpp` is atomic objects; `codegen/vir/assembly-code.cpp` is inline assembly; `codegen/gen/vector-code.cpp` is a vector's object and its operators
  over `lane-operations.h`; the builtins that are
  x86-64 instructions are in `arch/x64/codegen/builtin-code.cpp` (`include/codegen/x86-builtins.h`).
  Every walker function is a template over its target (`walk/target.h`: the
  VIR builder), compiled once;
- `arch/x64/as/`: the x86-64 assembler, AT&T syntax with MC's encodings:
  operands, the encoder (REX, VEX and EVEX) and the dispatcher in `asm.cpp`
  (shared header `x64.cppm`), one file per instruction family (`sys.cpp`,
  `gpr.cpp`, `x87.cpp`, `sse.cpp`, `avx.cpp`, `tile.cpp`), `intel.cpp` for `.intel_syntax noprefix`; `vtest vas-obj` checks `x86-*.s` (ELF) and `win64-*.s` (COFF).  The
  x86-64 target's feature table is `include/arch/x64/x86features.h`.
- `platform/linux/`: the ELF writer (`elf.cpp`: relocations, string table,
  file layout as LLVM MC).
- `platform/darwin/`: the Mach-O writer; vlink's Mach-O programs, dylibs and bundles
  (`macho-linker.cpp`: chained fixups, `__unwind_info` from the objects'
  compact unwind, ad-hoc signature, chosen when the first input is Mach-O;
  `macho-library.cpp`: .tbd files and dylibs, by `-l` and `-framework`;
  `macho-exports.cpp`: the exports trie; `macho-debug-map.cpp`: an object's
  compile unit, for the symbol table's debug map).
- `platform/win/`: Windows x64 (x86_64-w64-mingw32, doc/PLAN-win64.md).
  COFF objects (`coff.cpp`: the writer, as MC's WinCOFFObjectWriter;
  `unwind.cpp`, `unwind-arm64.cpp`: `.xdata`/`.pdata` from the SEH frames, as Win64EH and as arm64's), in the
  obj module; `obj_set_format(o, OBJ_COFF)` selects it (obj.h, "COFF"),
  which the code generator's `-c` (codegen/unit-emit.cpp) and the driver's
  `.s`/`.S` path do for the target.  The assembler's COFF directives
  (`.def`, `.section` flags and COMDAT, `.seh_*`, ...) are
  `as/coff-directives.cpp`.  vlink's PE/COFF linker for MinGW x86-64 (`pe-linker.cpp`,
  one TU like `ld/ld.cpp` that #includes `pe-options.cpp`, `pe-input.cpp`,
  `pe-resolve.cpp`, `pe-export.cpp`, `pe-layout.cpp`, `pe-write.cpp`; model in
  `pe-linker-internal.h`, COFF/PE constants in `include/platform/win/coff-format.h`, shared with `coff.cpp`): chosen
  when the first input is COFF x86-64 or by `-m i386pep`; ld.lld's MinGW
  command line, output byte-identical to lld's (doc/PLAN-win64.md WIN7).
- `arch/wasm/as/`: the WebAssembly assembler (`as.cpp`: directives and data, `instructions.cpp`
  and the opcode table, `dwarf-line.cpp`: `.file`/`.loc` to `.debug_line`), LLVM MC's text
  syntax; `wasm::assemble_with` (`include/arch/wasm/as/wasmas.h`) is what the code generator
  and `vasm --target=wasm32|wasm64-...` call.  Objects are byte-identical to `clang -c`
  (`vtest vas-obj-wasm`).
- `arch/wasm/vir/`: VIR lowered to WebAssembly in LLVM's assembly syntax: `function.cpp` (frame,
  exceptions, locals, debug rows), `control-flow.cpp` (branches as `block` and `loop`),
  `expression.cpp` (what is computed on the operand stack), `instructions.cpp`, `calls.cpp` (signatures, calls and tail
  calls, variadic arguments, `setjmp`), `wide.cpp` (`__int128`, binary128, vectors) and
  `inline-assembly.cpp`.  There is no register allocator: a value is a local.
- `platform/wasm/`: the WebAssembly object writer (`wasm.cpp`, as MC's WasmObjectWriter) and
  vlink's WebAssembly linker (`wasm-linker.cpp`: options, driver, messages, stub libraries;
  `wasm-linker-input.cpp`: objects, archives, the symbol table; `wasm-linker-layout.cpp`:
  liveness, memory, indexes, the synthetic functions; `wasm-linker-write.cpp`: the module;
  model in `wasm-linker-internal.h`, the format's constants in
  `include/platform/wasm/wasm-format.h`): wasm-ld's command line, chosen by `-m
  wasm32|wasm64`, by the name `wasm-ld` or when the first input is a WebAssembly object;
  output byte-identical to wasm-ld 24's (`vtest vlink-wasm`).  No `-r`, `-shared`, `-pie` or
  LTO.
- `runtime/`: vcc's run-time support library for x86_64-w64-mingw32
  (`libvccrt.a`, WIN7R; `cmake --build --preset vcc --target vccrt` runs `runtime/build.sh`, CC and
  AR as parameters, default vcc's own v++ and var: no LLVM tool): the helpers generated code calls (`__int128` division
  and shifts, `__int128` <-> float conversions, `__float128` soft float,
  `_Float16`/`__bf16` narrowings, complex `*` and `/`, powi) and
  `___chkstk_ms` (`stack-probe.S`), our own code from the helpers'
  specifications (no compiler-rt or libgcc source); one rounding routine
  (`float-rounding.c`) and one bit-layout module (`float-encoding.c`) for
  every format, internal names `__vccrt_*`, no libc or libm.  Rules that
  keep it buildable by vcc are in `runtime-internal.h`.
- `frontend/pp/`, `frontend/cplusplus/c/` and `codegen/` (with `arch/<cpu>/codegen/`) are directories of
  files by topic, one internal partition each (`internal.cppm`) with the types
  and prototypes the files share.  Every file compiles alone (no unity build: it made
  the C++ front end one 35 s TU).
  C's functions are made as VIR in `frontend/cplusplus/c/lower/` with the library that C++'s are made with
  (`codegen/gen/`), and what it declines by the walker over C's tree (`codegen/walk/`, doc/PLAN-c-lowering.md):
  `tree.h` is typed views of the nodes, `lowering.cpp` types, slots and the function, and `expressions.cpp`,
  `calls.cpp`, `statements.cpp`, `wide.cpp`, `vectors.cpp`, `builtins.cpp` and `processor-builtins.cpp` the rest.
  What code generation is given of a C unit is `cc::Unit`
  (`include/frontend/cplusplus/c/unit.h`); the parser's `cc::Context` stays in `frontend/cplusplus/c/`.
- `test/`: the test inputs (`test/vcc/` our regression tests, `diag/`,
  `vir/`, `abi/`, `vas/`, the vendored `gcc-torture/`, `tcc-tests2/`,
  `c90/`, ...; the runtime in `rt/`) and `test/fuzz/` (doc/TESTING.md, "Fuzzing").
- `tools/`: every script that regenerates checked-in source (`gen-*`); the Python that is left is listed in
  scripts/README.md.

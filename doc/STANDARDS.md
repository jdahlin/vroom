# Standards vroom implements

One table of every external specification the tree follows: where the text
comes from, where the code is, how code cites it, what tests it, and where
citations are still thin.  Spec text is never copied into the tree (licences);
a short quote in a comment is fine.  Fetch what has a script with
`src/scripts/fetch-testsuites.sh` (`spec`, `itanium-abi`, `llvm`, ...).

Counts below are from `grep` over `src/` on 2026-12-13 and show where
citations are dense or sparse; they are not coverage numbers.

## Citation conventions that exist today

| Marker | Meaning | Checked by |
| --- | --- | --- |
| `[expr.add]`, `[class.mem]/3` | C++ standard (n4861) subclause and paragraph | `vtest check spec-refs` (labels exist, quoted grammar matches) |
| `[abi:NAME]` (472 uses) | Itanium ABI section or mangling production | `vtest check spec-refs` |
| `[ext:NAME]` (887 uses) | a clang/GCC extension, named in `ext/grammar.inc` | `vtest check spec-refs`, `vtest check cxx-spec-anchors` |
| `[impl.NAME]` (724 uses) | an implementation choice the standard leaves open | `vtest check cxx-spec-anchors` |

`vtest check cxx-spec-anchors --check`: no analysis function of 40+ lines
without a `[label]`; its baseline is empty today.  Nothing equivalent exists
for any other standard below.

## C and C++ language

| Standard | Code | Citations | Tests |
| --- | --- | --- | --- |
| C++20 (n4861), `work/spec/cxx-spec/` | `frontend/cplusplus/` (parser, sema, lower, driver) | dense: ~3300 files carry `[x.y]` labels | `cxx-spec-refs`, `cxx-spec-anchors`, `cxx-spec-conformance` (the standard's own examples, expectations in `src/test/cxx/spec/n4861`), `cxx-sema` (vs clang's SemaCXX, SemaTemplate), `cxx-run`, `cxx-syntax-conformance` |
| C11 / GNU C (clang's layout and constant rules) | `frontend/c/` (legacy) | sparse: 15 files cite section numbers; no C standard text in `work/spec` | `vcc-sema`, `vcc-ctests` (gcc-torture, tcc-tests2, c90, c-testsuite) |
| Preprocessor (C and C++ phase 4) | `frontend/pp/`, `frontend/lex/` | by clang parity, not by clause | `vcc-diff.py` modes (-E, -dM, -M, -H, -dD), `cxx-pp.py`, `vtest suite cxx-include-guard`, fuzzing |
| clang/GCC builtins, attributes | `frontend/*/`, `arch/*/codegen/` | `[ext:]` in C++ only | `vcc-builtins.py`, `vtest suite x86-intrinsics`, `vtest suite bitint` |

## ABIs

| Standard | Code | Citations | Tests |
| --- | --- | --- | --- |
| Itanium C++ ABI (`work/spec/itanium-abi-*.tsv`) | `frontend/cplusplus/abi/itanium/` (mangler by ABI section), class layout, vtables, RTTI, EH lowering | dense in the mangler (`[abi:]`); thinner in layout, vtable, ctor/dtor variants | `cxx-mangle-unit`, `cxx-mangle` (clang's mangling tests), `cxx-mangle-same`, `cxx-sema` layouts vs `-fdump-record-layouts`, `vcc-abi` (C++ in `src/test/cxx/abi`) |
| Microsoft C++ mangling and layout (in progress) | `frontend/cplusplus/abi/microsoft/` | `doc/SPEC-msvc-mangling.md`, `doc/SPEC-msvc-layout.md` are our own write-ups, not a vendor spec | `cxx-mangle-ms.py`, `src/test/cxx/mangle-ms`, `layout-ms`, `msvc-interop` |
| AAPCS64 and Apple arm64 | `arch/a64/codegen/` (`calls`), `arch/a64/vir/calling-convention.cpp` | 33 files mention AAPCS | `vcc-abi` (clang/vcc x caller/callee under qemu, `--host` for Apple), `vcc-abi-generated`, `vcc-bitint-abi` |
| System V x86-64 | `arch/x64/codegen/abi.cpp`, `arch/x64/vir/` | 46 files mention SysV | `vcc-abi`, `vcc-x86.py` |
| Microsoft x64 (MinGW-w64) | `arch/x64/codegen/abi-win64.cpp` | paused | `vcc-abi --target win64` (Wine), `src/test/win64` |

## Binary formats, unwind and debug data

| Standard | Code | Citations | Tests |
| --- | --- | --- | --- |
| ELF (x86-64, arm64 psABI relocations, TLS, PIC) | `platform/linux/elf.cpp`, `ld/`, `dso.cpp`, `dynamic-executable.cpp`, `arch/*/ld`, `arch/*/obj/fixup.cpp` | by MC/lld behaviour; few section numbers | `vlink-dyn`, `vlink-opts`, `vlink-bad`, `vcc-pic`, `var-cmp`, `vobjcopy-*`, `VCC_LDCMP` (loaded image = lld's) |
| COFF / PE | `platform/win/coff.cpp`, `unwind.cpp`, `pe-linker.cpp`, `include/platform/win/coff-format.h` | constants named after the spec | `vlink-pe`, `vlink-pe-bad`, `vnm-coff`, `vas-obj` (win64), byte-identical to lld/MC |
| Mach-O (chained fixups, ad-hoc signature) | `platform/darwin/`, `macho-linker.cpp` | by Apple tool behaviour | `vlink-macho`, `vcc-darwin-s` |
| DWARF 4/5 (`doc/PLAN-debuginfo.md`) | line tables, then locations and types | 33 files mention DWARF | `vcc-dwarf`, `debug-info`, `debug-values`, `debug-coverage`, `cxx-debug-lines` |
| CFI / `.eh_frame` | codegen CFI directives | few | `vcc-cfi` |
| Itanium EH tables (LSDA, `.gcc_except_table`) | `doc/PLAN-vir-eh.md` | 27 files mention LSDA | `vcc-eh`, `vcc-eh --lsda` (`src/scripts/lsda.py`) |
| Win64 SEH, `.xdata`/`.pdata` | `platform/win/unwind.cpp`, `.seh_*` | 16 files | `vcc-win64 --seh` (paused) |
| ar archive format | `common/archive-reader.cpp`, `utils/ar.cpp` | n/a | `var-cmp`, `vtest suite vsh` |

## Instruction sets and assembler syntax

| Standard | Code | Tests |
| --- | --- | --- |
| Arm A64 encodings, system registers | `arch/a64/as/` | `vas-enc` (vs llvm-mc), `vas-obj`, `vas-corpus` |
| x86-64 (REX, VEX, EVEX, x87, SSE, AVX) | `arch/x64/as/` | `vas-enc`, `vas-obj`, `vtest suite x86-intrinsics`, `vcc-f80.sh` |
| GNU as syntax and directives | `as/` | `vas-obj`, `vas-corpus`, `vas-mutate` |
| IEEE 754 (binary128, x87 80-bit) | `include/common/softfloat.h` | `vcc-ldconst`, `vccrt-test`, `common-test` |

## Output formats

| Standard | Code | Tests |
| --- | --- | --- |
| SARIF 2.1.0 | `diag/` | `sarif-check.py` (official schema once fetched), `vcc-mutate --formats` |
| Makefile depfiles (`-M`, `-MD`) | `driver/depfile.cpp` | `vcc-diff deps`, `cxx-depfile` |

## Where closer alignment comments are most needed

Read from the table, not yet measured per function.  Candidates in order:

1. **Itanium layout, vtables, ctor/dtor variants, RTTI, guard variables**:
   mangling is cited section by section, the rest is not.  Add `[abi:...]`
   labels (the ABI index has the section names) and extend
   `cxx-spec-refs.py` to cover them.
2. **C front end vs C11**: no spec text in `work/spec`, 15 files cite it.
   Decide whether it is worth a `c-spec` fetch (C23 draft is free) or stays
   "clang is the reference".
3. **DWARF, CFI, LSDA, SEH emission** carry the specifications' names
   (`include/common/dwarf.h`, `obj.h`'s `UWOP_`/`UNW_FLAG_`) and links, in
   `codegen/debug-unit.cpp`, `as/dwarf-line-table.cpp`,
   `as/call-frame-information.cpp`, `ld/eh-frame-header.cpp`,
   `codegen/eh-table.cpp` and `platform/win/unwind.cpp`.  Left: the debug
   section readers (`ld/`), and no script checks these citations.
4. **ELF/COFF/Mach-O writers and linkers**: they match LLVM MC and lld byte
   for byte, so the comment should name the psABI relocation or PE section the
   code applies, not just "as lld does".
5. **AAPCS64 / SysV / Win64 argument classification**: cite the rule number
   (AAPCS64 B.x, SysV 3.2.3 classes) at each classification step.

## Proposed gates (not built)

- Extend `vtest check cxx-spec-anchors` to the files in rows 1, 3 and 4: a
  function over N lines in an emitter needs a `[label]`, baseline empty.
- A `src/scripts/standards.py` that lists, per standard, citations and tests from
  this table, so it cannot go stale silently.

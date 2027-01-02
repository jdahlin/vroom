# Modules in layers

Open steps with an issue: [#2192](https://github.com/jdahlin/vroom/issues/2192), [#2193](https://github.com/jdahlin/vroom/issues/2193).

Steps LY0-LY8; all are done but for one move of LY7 (mangling out of `lower`) and what
LY6 names as left.  Update a step's status in the last section when it changes.

Goal: every module depends only on modules below it, a module's internals are
used by that module alone, and a check in CI keeps it so.  This is worth having
whatever happens with C++20 modules, and is what they would need first: a named
module cannot import in a circle.

## What is there today

Measured on 17dfb657 (2026-12-25), before the check, in two ways: the `#include "..."` lines of `src/`
(without `bin/`, `test/`, `tools/`, `runtime/`, `headers/`, `third_party/`), and
the undefined and defined symbols of the 708 objects of the library modules
(x86-64 Linux host).

By directory there are three include cycles:

| Cycle | What it is |
|---|---|
| `codegen`, `driver`, `frontend/cplusplus/c`, `frontend/cplusplus`, `frontend/pp`, `frontend/` | real, held by 7 includes (below) |
| `common`, `port`, `obj`, `arch` | names, but for `common` and `port`: see "Not cycles" |
| `ld`, `platform` | names only |

and one that the includes hid: `diag/` included `pp-internal.h` (14 files), and
`frontend/pp/` called 16 functions defined in `diag/` through prototypes in `pp.h`
(gone, LY5).

### Not cycles

These go away when a file counts for the module it belongs to, not for its
directory.  No code changes.

- `obj` and `arch`: `obj.h` needs only the relocation numbers
  (`arch/*/reloc.h`); the A64 encoder (`a64.h`) needs `obj::ElfVal`.  Two
  modules in one directory.
- `ld` and `platform`: `macho-linker.cpp` and `pe-*.cpp` are the linker's
  (namespace `ld`, declared in `ld/ld.h`); `coff-format.h` is constants that
  include nothing of ours.
- `port` and `arch`: `x86native.h` needs only `x86features.h`, a table.

`common` and `port` do use each other.  They stay two modules, `port` above
`common`, and all I/O is in `port`: `common` does none, and includes nothing of
`port`'s.

### The real cycle

| Edge | Includes | What it needs |
|---|---|---|
| `pp` -> `frontend/cplusplus/c` (gone, LY1) | `pp-internal.h` | `keywords.h`: identifier ids, directive names included |
| `codegen` -> `driver` (gone, LY2) | `codegen-internal.h` | the phase timers, two lines at the end of `unit-emit.cpp` |
| `frontend/cplusplus/c` -> `driver` (gone, LY3) | `cc-internal.h:36` | the declaration cache, which works on the C parser's state and nothing of the driver's |
| `frontend/cplusplus/c` -> `codegen` (gone, LY4) | `cc-internal.h:35`, `ast-builder.cpp:7`, `translation-unit.cpp:3`, `ast-builder.h:32` | `codegen_unit_emit`, `PrebuiltFunctions`, `codegen_label_reference` |

With the first three gone and the last inverted, no include cycle is left
(`vtest --check layering`).

## The layers

A module uses only modules above it in this table, and of those only the ones
listed.  The code of it is `src/bin/vtest/check-modules.cpp`, which decides when the
two differ.

| Module | Files | Uses, besides facts, common and port |
|---|---|---|
| `facts` | `arch/a64/reloc.h`, `arch/a64/features.h`, `include/arch/x64/` | nothing at all |
| `common` | `common/`, `coff-format.h`, `host/attributes.h`, `int128.h`, `overflow.h` | (facts only) |
| `port` | `port/`, the rest of `include/host-*` | (facts and common) |
| `vir` | `vir/` | |
| `lex` | `frontend/lex/` | |
| `obj` | `obj/`, `arch/*/obj/`, the writers in `platform/` | |
| `frontend-tables` | `include/frontend/*` but `ast.h`; `include/frontend/itanium/` | |
| `ld` | `ld/`, `arch/*/ld/`, `macho-linker.cpp`, `pe-*` | |
| `a64-encoder` | `include/arch/a64/` but `reloc.h` and `features.h` | obj |
| `diag` | `diag/` | lex |
| `pp` | `frontend/pp/` | lex, frontend-tables, diag |
| `as` | `as/`, `arch/*/as/`, `apple-dialect-translate.cpp` | obj, a64-encoder |
| `c` | `frontend/cplusplus/c/`, `include/frontend/ast.h` | lex, frontend-tables, diag, pp |
| `codegen` | `codegen/`, `arch/*/codegen/`, `arch/*/vir/` | vir, obj, frontend-tables, a64-encoder, diag, pp, as, c |
| `c/lower` | `frontend/cplusplus/c/lower/` | vir, obj, lex, frontend-tables, diag, pp, c, codegen |
| `cplusplus-headers` | `include/frontend/cplusplus/`, `frontend/cplusplus/internal.cppm` | lex, frontend-tables, diag, pp, c |
| `cplusplus-lexer` | `lexer/` | those of `cplusplus-headers`, and it: so every row below |
| `cplusplus-parser` | `parser/`, `intro/`, `ext/`, `pragmas/`, `diff/` | the lexer |
| `sema/syntax` | `sema/syntax/` | |
| `sema/model` | `sema/model/` | |
| `sema/storage` | `sema/storage/` | model |
| `sema/context` | `sema/context/`, `sema/diagnostic-sink.h` | syntax, model, storage |
| `sema/rules` | `sema/rules/` | syntax, model, context |
| `sema/lower` | `sema/lower/` | model, storage, context; vir, obj, codegen |
| `cplusplus` | `driver/`, `dump/`, `sema.cpp` | all above |
| `rust` | `frontend/rust/` | vir, lex, frontend-tables, pp, c, codegen |
| `driver` | `driver/` | all above |
| `programs` | `bin/` | all |

`codegen` above `c` is how it is, not how it should stay.  C's functions are built onto `codegen/gen/`, as those of
C++ and Rust ([PLAN-c-lowering.md](PLAN-c-lowering.md)); what still reads C's AST is the data of variables
(`data-objects.cpp`), `-Wpsabi` and a few questions about symbols.  When they are C's, `codegen` drops below every
front end ([PLAN-c-cxx-sharing.md](PLAN-c-cxx-sharing.md), U2 to U4).

## Steps

Each is one PR, and takes its lines out of the baseline.  LY1-LY3 are moves with
identical objects except for names; LY4 is the one that changes structure.

**LY0. The check.**  `vtest --check layering` (`src/bin/vtest/check-modules.cpp`), in
CI, with three rules:
- `above`: an include goes only where the table allows;
- `internal`: a header outside `include/` belongs to its module;
- `io`: `common` uses no stdio stream and no header of the system's I/O.
  `<stdio.h>` itself is allowed, for `snprintf`.

A file no row of the table matches is an error.  An include that
is wrong and still there says so on its line (`/* layering: ... */`): the check fails
on any other, and on a line that says so and is right.  It sees includes, not calls: a prototype
written where it does not belong hides an edge, as `pp.h` did for `diag/`.

**LY1. The keywords** to `frontend/lex/` (`include/frontend/lex/keywords.h`), not to
`pp/` as first planned: they are linked with the lexer, which `pp` and `c` both use.
The ids stay in namespace `cc`; renaming them touches 22 files and can follow.
Done.

**LY2. The phase timers** from `driver.h` to `port/phase-times.h`: the counters by
phase and the three times.  The totals of bytes and tokens stay the driver's.
Done.

**LY3. The declaration cache** to `frontend/cplusplus/c/`, with a header of C's own; `v++`
has the one function it uses, `declaration_cache_statistics_format`, from `cc.h`.
With it, Rust's arrays: `common/vector.h`, not the C++ front end's `OwnedArray`.
That one and `StableArray` are in `common/` since: what they need of `port/` is a
parameter, their memory.
Done.

**LY4. C no longer calls code generation.**
- `translation_unit_run` takes the generator as a function argument, which
  `vroom/compile.cpp` passes.  The call stays at the same point, between the last
  check and the end of the replay region, so no state changes lifetime.
- What the C++ and the Rust front end asked of code generation through the AST
  builder (emit, the prebuilt functions, close) is `codegen/built-unit.cpp`, once
  for both.
- `ast_builder_label_address_taken` only marks the label; its caller asks `codegen`
  for the reference.

Done.

**LY5. `diag` below `pp`** (`DECISIONS.md`, "Diagnostics"): `include/diag/diag.h`,
namespace `diag`.
- `diag::Engine` is a unit's diagnostics: the records, the counts, the `#pragma
  diagnostic` state.  `pp::Context` has one; the other modules get it from
  `pp::diagnostics(p)`.
- `diag::SourceMap` is what it asks of the locations' owner: seven functions (file,
  line, presumed place, system header, end of a token, and the two on macros).
  `frontend/pp/source-map.cpp` has the preprocessor's.
- `pp::Opts` begins with `diag::Options`, so no option is stored twice.

The assembler, the linker and the driver do not report through it yet: #2155.  Done.

**LY6. `codegen` off the C parser's state.**  Done.  `cc::Unit`
(`include/frontend/cplusplus/c/unit.h`) is what code generation is given: the AST, 17 fields
beside it, and the functions of the C front end it calls.  `cc::Context`, which
derives from it, is in `frontend/cplusplus/c/context.h`, and only the C front end includes it;
C++ and Rust, which build the AST through `ast-builder.h`, have a `cc::Unit` too.
Most of the readers went with C's walker.
Left: `cc::Unit` owns the functions that C++ and Rust built
(`codegen::gen::PrebuiltFunctions *`), so `unit.h` declares a type of the layer above
it, which the check does not see.  Code generation should hold them.

**LY7. The modules inside `cplusplus`.**  The table lists them (above); they share
their headers, so only the direction is checked between them.  This took over the
include rules of `cxx-layering`, whose other rule is `vtest --check
cxx-record-writers`.  The nine tables (`.inc`) that the public headers took from
`parser/`, `lexer/`, `intro/` and `diff/` are in `include/frontend/cplusplus/`.
Done but for mangling (5,000 lines) out of `lower`.  It needs the model and the
context, and the vtable layout and linkage, which are `lower`'s: those two go below it.

`syntax`, `model`, `storage` and `context` stay as they are.

**LY8. `common` without `port`.**  Done.  `port` has the identifier table (`intern`),
the response files, `Lock` and `VLOCK` (`sync.h`), the reservations of the code
generator's buffers (`buffer-regions.h`) and the printer of `--help`
(`command-line-help.h`); the buffer no longer writes to a descriptor.  `fail.cpp` prints
and gives locks back through `common::FailureHost`, which `port/failure.cpp` installs
before `main`; a failure before that ends with its status and no message.

## C++20 modules afterwards

Their own plan: [PLAN-modules.md](PLAN-modules.md).  What was measured (clang 18, x86-64, 2026-12-25): `sema.h` as a
header unit compiles as fast as the precompiled header (10 `sema/` files at
`-O2`: 4.45 s and 4.43 s of CPU), so build time is no reason for them.  Named
modules were not measured.  What they would add is that a name not exported
cannot be used: `VPRIV` marks such functions today and expands to nothing.  LY0's
second rule gives most of that at the level of headers.  If they are tried,
`vir` is the first candidate: it uses `base` alone and has its internal header
apart already.

## Decisions

Made (2026-12-25): `common` and `port` are separate modules, `port` may use `common`,
and all I/O is in `port`.
LY4's generator is a function argument, not a split of `translation_unit_run` into open,
parse and close, which would move the `setjmp` and the replay regions.

LY8: locks, memory reservation and CRC stay in `port`, and what needs them moves up to
it; `fail.cpp` stays in `common` and calls what `port` installs.

## Status

LY0 done 2026-12-25.  The baseline starts with 36 lines: 24 `above` (15 of them
`common` on `port`, 4 `c` on `codegen`, 2 `rust` on `cplusplus`, and one each `pp` on
`c`, `codegen` on `driver`, `c` on `driver`), 9 `internal` (`driver` on 5
`ppdata-*.inc`, 3 on `ccint.h`, `codegen` on the assembler's `operand.h`) and 3 `io`.

LY1 done 2026-12-25: every object identical but `keywords.cpp`'s, which moved.  35
lines left in the baseline.

LY2 done 2026-12-25: `codegen` includes nothing of the driver's.  Five files took
`common/literal.h` through `driver.h` and now include it.  34 lines left.

LY7's table done 2026-12-25, on top of pull request 1654, with no new line in the
baseline: 34, of which `buffer.h`'s use of `port/` is `file.h` where it was `fd.h`.

LY3 done 2026-12-25.  29 lines left.  Rust's `resize` now fills new elements, where
`OwnedArray`'s left them unset.

LY4 done 2026-12-25.  25 lines left; no front end is on a line of `above`.

LY5 done 2026-12-25: 25 lines left, as before; the hidden edge had none.

LY6 done 2026-12-25: 24 lines left.

LY8 done 2026-12-25: 6 includes left, all `internal`: `driver` on 5 `ppdata-*.inc` and
`codegen` on the assembler's `operand.h`.

2026-12-26: 1 line left.  The predefine tables the driver read out of `frontend/pp/` are its
own headers now (`include/frontend/pp/predef-data*.h`); `frontend/pp/feature-answers.h` has the `__has_*` answers.

# Plan: modules in layers

A proposal (2026-12-25), nothing started.  Steps LY0-LY7; update a step's
status in the last section when it changes.

Goal: every module depends only on modules below it, a module's internals are
used by that module alone, and a check in CI keeps it so.  This is worth having
whatever happens with C++20 modules, and is what they would need first: a named
module cannot import in a circle.

## What is there today

Measured on 17dfb657 in two ways: the `#include "..."` lines of `src/`
(without `bin/`, `test/`, `tools/`, `runtime/`, `headers/`, `third_party/`), and
the undefined and defined symbols of the 708 objects of the library modules
(x86-64 Linux host).

By directory there are three include cycles:

| Cycle | What it is |
|---|---|
| `codegen`, `driver`, `frontend/c`, `frontend/cplusplus`, `frontend/pp`, `frontend/` | real, held by 7 includes (below) |
| `common`, `port`, `obj`, `arch` | mostly names: see "Not cycles" |
| `ld`, `platform` | names only |

and one that the includes hide: `diag/` includes `pp-internal.h` (14 files), and
`frontend/pp/` calls 16 functions defined in `diag/` through prototypes in `pp.h`.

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
- `common` and `port`: they do use each other (14 and 21 includes: `fail.h` and
  `scoped-cleanup.h` one way, `fd.h`, `sync.h`, `memory.h` and `job-regions.h` the
  other).  They are one layer, `base`, and every tool links both.

### The real cycle

| Edge | Includes | What it needs |
|---|---|---|
| `pp` -> `frontend/c` | `pp-internal.h:43` | `keywords.h`: identifier ids, directive names included |
| `codegen` -> `driver` | `codegen-internal.h:72` | the phase timers, two lines at the end of `unit-emit.cpp` |
| `frontend/c` -> `driver` | `cc-internal.h:36` | the declaration cache, which works on the C parser's state and nothing of the driver's |
| `frontend/c` -> `codegen` | `cc-internal.h:35`, `ast-builder.cpp:7`, `translation-unit.cpp:3`, `ast-builder.h:32` | `codegen_unit_emit`, `PrebuiltFunctions`, `codegen_label_reference` |

Checked on the include graph: with the first three gone and the last inverted,
no include cycle is left.  `diag` and `pp` remain (LY5).

## The layers

A module may include modules of lower layers, as listed; never its own layer's
others or a higher one's.

| Layer | Module | Files | Uses |
|---|---|---|---|
| 0 | `facts` | `arch/*/reloc.h`, `x86features*`, `coff-format.h` | nothing |
| 1 | `base` | `common/`, `port/`, `include/host-*` | facts |
| 2 | `vir` | `vir/` | base |
| 2 | `lex` | `frontend/lex/` | base |
| 2 | `obj` | `obj/`, `arch/*/obj/`, the writers in `platform/` | facts, base |
| 2 | `frontend-tables` | `include/frontend/*` but `ast.h`; `include/frontend/itanium/` | base |
| 2 | `ld` | `ld/`, `arch/*/ld/`, `macho-linker.cpp`, `pe-*` | facts, base |
| 3 | `a64-encoder` | `include/arch/a64/a64.h` and its tables | obj |
| 3 | `pp` | `frontend/pp/`, `diag/` | lex, frontend-tables |
| 4 | `as` | `as/`, `arch/*/as/`, `apple-dialect-translate.cpp` | a64-encoder, obj |
| 4 | `c` | `frontend/c/`, `include/frontend/ast.h` | pp, lex, frontend-tables, facts |
| 5 | `codegen` | `codegen/`, `arch/*/codegen/`, `arch/*/vir/` | c, as, a64-encoder, obj, vir, pp, frontend-tables |
| 6 | `cplusplus` | `frontend/cplusplus/` | codegen, c, pp, lex, vir, frontend-tables |
| 7 | `driver` | `driver/` | all but ld |
| 8 | programs | `bin/` | all |

`base` is open to every layer and left out of the column above layer 2.

`codegen` above `c` is how it is, not how it should stay: `codegen` reads C's AST.
`PLAN-cxx-vir.md` replaces that with VIR; then `codegen` drops below both front
ends.  This plan does not wait for it and does nothing it would undo.

## Steps

Each is one PR.  LY1-LY3 are moves with identical objects except for names;
LY4 is the one that changes structure.

**LY0. The check.**  `vtest check layering`: the table above as data in
`src/bin/vtest/check-layering.cpp`, beside `cxx-layering`, a file assigned by its
longest matching path.  Two rules: an include may only go where the table
allows; a header outside `include/` belongs to its module (`ccint.h` counts as
internal).  Known violations go in `src/scripts/layering.baseline`, which may only
shrink.  A file no row matches is an error.  It starts with 7 lines for the
first rule and 8 for the second (`codegen` on `ccint.h` and on
`arch/x64/as/operand.h`, `driver` on 5 `ppdata-*.inc`, `as` on `a64sysreg.inc`).
*Done when* it runs in CI with a selftest and an upward include fails it.

**LY1. The keywords** to `include/frontend/pp/keywords.h` and
`frontend/pp/keywords.cpp`.  The ids stay in namespace `cc` in this step; renaming
them touches 22 files and can follow.

**LY2. The phase timers** (`phase_counters`, `phase_add`, `emit_nanoseconds`) from
`driver.h` to `port/`.  `unit-emit.cpp:1172` also declares a
`driver_emit_nanoseconds` that looks like a leftover of a rename: delete it.

**LY3. The declaration cache** to `frontend/c/`.  `sources.cmake` already takes it
out of the driver's sources by hand, and that exception goes.  Outside C only
`v++` uses it, for `declaration_cache_statistics_format`.

**LY4. C no longer calls code generation.**
- `translation_unit_run` takes the generator as a function argument, passed by
  `driver/job.cpp`.  The call stays at the same point, between the last check
  and the end of the replay region, so no state changes lifetime.  Splitting the
  function into open, parse and close is cleaner but moves the `setjmp` and the
  replay regions; not here.
- `ast_builder_emit` goes: its caller, the C++ front end, is above `codegen` and
  calls it directly.
- `PrebuiltFunctions`: `ast-builder.h` forward declares it; the C++ side makes
  and destroys it.
- `codegen_label_reference`: `ast_builder_label_*` only mark the label, and their
  C++ callers ask `codegen` for the reference.

*Done when* the baseline's first rule is empty, objects over the C and C++ suites
are byte-identical to before, and compile time is unchanged.

**LY5. `diag` and `pp`** are one module until this step.  To split them,
`diag/` needs a location interface (file, line, macro backtrace: the 8 `pp`
functions it calls) in place of `pp-internal.h`, and its functions their own
header and namespace (they are in `pp` today).  Worth doing only if diagnostics are to
be used without the preprocessor; decide then.

**LY6. `codegen` off `ccint.h`**, the C parser's own state.  It reads 52 distinct
`c->` names, some of them the AST's.  The AST part is already apart
(`struct Ast`, the first member); the rest is either moved there or passed in.
Check against `PLAN-cxx-vir.md` first: what that deletes is not worth moving.

**LY7. `sema.h`**, 12436 lines, included by 142 files under `sema/`.  Split by
clause, as `sema/` is.  An edit rebuilds every file that includes it, and it is also
the module's precompiled header, so splitting alone saves no rebuild: the
precompiled part must become the stable part (syntax, entities, types), with
the clause headers outside it.  Measure first: which parts change most
(`git log -L` or per-range blame), and the cold build, which the precompiled header
took from 36 s to 24 s.

Order: LY0 first, then LY1-LY3 in any order, then LY4.  LY5-LY7 are independent of
each other.

## C++20 modules afterwards

Not a step.  What was measured (clang 18, x86-64, 2026-12-25): `sema.h` as a
header unit compiles as fast as the precompiled header (10 `sema/` files at
`-O2`: 4.45 s and 4.43 s of CPU), so build time is no reason for them.  Named
modules were not measured.  What they would add is that a name not exported
cannot be used: `VPRIV` marks such functions today and expands to nothing.  LY0's
second rule gives most of that at the level of headers.  If they are tried,
`vir` is the first candidate: it uses `base` alone and has its internal header
apart already.

## Decisions needed

1. `common` and `port` as one layer (proposed), or split so that `port` is below.
2. LY4's function argument (proposed), or the split of `translation_unit_run`.
3. LY5: whether diagnostics should stand alone.

## Status

Nothing started.

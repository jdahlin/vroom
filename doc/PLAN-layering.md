# Modules in layers

Steps LY0-LY8; LY0-LY2 are done.  Update a step's status in the last section when it
changes.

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
| `codegen`, `driver`, `frontend/c`, `frontend/cplusplus`, `frontend/pp`, `frontend/` | real, held by 7 includes (below) |
| `common`, `port`, `obj`, `arch` | names, but for `common` and `port`: see "Not cycles" |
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

`common` and `port` do use each other.  They stay two modules, `port` above
`common`, and all I/O is in `port`: `common` does none.  What `common` takes from
`port` today is LY8.

### The real cycle

| Edge | Includes | What it needs |
|---|---|---|
| `pp` -> `frontend/c` (gone, LY1) | `pp-internal.h` | `keywords.h`: identifier ids, directive names included |
| `codegen` -> `driver` (gone, LY2) | `codegen-internal.h` | the phase timers, two lines at the end of `unit-emit.cpp` |
| `frontend/c` -> `driver` | `cc-internal.h:36` | the declaration cache, which works on the C parser's state and nothing of the driver's |
| `frontend/c` -> `codegen` | `cc-internal.h:35`, `ast-builder.cpp:7`, `translation-unit.cpp:3`, `ast-builder.h:32` | `codegen_unit_emit`, `PrebuiltFunctions`, `codegen_label_reference` |

Checked on the include graph: with the first three gone and the last inverted,
no include cycle is left.  `diag` and `pp` remain (LY5).

## The layers

A module uses only modules above it in this table, and of those only the ones
listed.  The code of it is `src/bin/vtest/check-modules.cpp`, which decides when the
two differ.

| Module | Files | Uses, besides facts, common and port |
|---|---|---|
| `facts` | `arch/a64/reloc.h`, `include/arch/x64/` | nothing at all |
| `common` | `common/`, `coff-format.h`, `host/attributes.h`, `int128.h`, `overflow.h` | (facts only) |
| `port` | `port/`, the rest of `include/host-*` | (facts and common) |
| `vir` | `vir/` | |
| `lex` | `frontend/lex/` | |
| `obj` | `obj/`, `arch/*/obj/`, the writers in `platform/` | |
| `frontend-tables` | `include/frontend/*` but `ast.h`; `include/frontend/itanium/` | |
| `ld` | `ld/`, `arch/*/ld/`, `macho-linker.cpp`, `pe-*` | |
| `a64-encoder` | `include/arch/a64/` but `reloc.h` | obj |
| `pp` | `frontend/pp/`, `diag/` | lex, frontend-tables |
| `as` | `as/`, `arch/*/as/`, `apple-dialect-translate.cpp` | obj, a64-encoder |
| `c` | `frontend/c/`, `include/frontend/ast.h` | lex, frontend-tables, pp |
| `codegen` | `codegen/`, `arch/*/codegen/`, `arch/*/vir/` | vir, obj, frontend-tables, a64-encoder, pp, as, c |
| `cplusplus` | `frontend/cplusplus/` | vir, lex, obj, frontend-tables, pp, c, codegen |
| `rust` | `frontend/rust/` | vir, lex, frontend-tables, pp, c, codegen |
| `driver` | `driver/` | all above |
| `programs` | `bin/` | all |

`codegen` above `c` is how it is, not how it should stay: `codegen` reads C's AST.
C's walker is to be rewritten onto `codegen/gen/`, as C++ and Rust are (`DECISIONS.md`,
2026-12-08); then `codegen` drops below every front end.  This plan does not wait
for it and does nothing it would undo.

## Steps

Each is one PR, and takes its lines out of the baseline.  LY1-LY3 are moves with
identical objects except for names; LY4 is the one that changes structure.

**LY0. The check.**  `vtest --check layering` (`src/bin/vtest/check-modules.cpp`), in
CI, with three rules:
- `above`: an include goes only where the table allows;
- `internal`: a header outside `include/` belongs to its module, and so does
  `ccint.h`;
- `io`: `common` uses no stdio stream and no header of the system's I/O.
  `<stdio.h>` itself is allowed, for `snprintf`.

A file no row of the table matches is an error.  Known violations are in
`src/scripts/layering.baseline`, which only shrinks: `--bless` takes out the lines
that are fixed and adds none.  It sees includes, not calls: a prototype
written where it does not belong hides an edge, as `pp.h` does for `diag/`.

**LY1. The keywords** to `frontend/lex/` (`include/frontend/lex/keywords.h`), not to
`pp/` as first planned: they are linked with the lexer, which `pp` and `c` both use.
The ids stay in namespace `cc`; renaming them touches 22 files and can follow.
Done.

**LY2. The phase timers** from `driver.h` to `port/phase-times.h`: the counters by
phase and the three times.  The totals of bytes and tokens stay the driver's.
Done.

**LY3. The declaration cache** to `frontend/c/`.  `sources.cmake` already takes it
out of the driver's sources by hand, and that exception goes.  Outside C only
`v++` uses it, for `declaration_cache_statistics_format`.  With it, `owned.h` from
`include/frontend/cplusplus/`, which the Rust front end uses too, to `common/`.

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

*Done when* no `above` line but `common`'s is left, objects over the C and C++ suites
are byte-identical to before, and compile time is unchanged.

**LY5. `diag` below `pp`**, as decided (`DECISIONS.md`, "Diagnostics"; TODO.md,
R24-64).  Until then they count as one module.  `diag/` needs a small source-map
interface (file, line, macro backtrace: the 8 `pp` functions it calls) in place of
`pp-internal.h`, and its functions their own header and namespace: they are in
`pp` today, declared in `pp.h`.

**LY6. `codegen` off `ccint.h`**, the C parser's own state.  It reads 52 distinct
`c->` names, some of them the AST's.  The AST part is already apart
(`struct Ast`, the first member); the rest is either moved there or passed in.
The rewrite of C's walker (above) deletes most of these readers: do this only if
that is far off.

**LY7. The modules inside `cplusplus`.**  Waits for pull requests 1656, which deletes the
old analysis, and 1662, which works on `sema2/rules/`; then the table lists them in place of
the one row, each using only those above it:

| Module | What it is | State (the owner's measure, as after 1656) |
|---|---|---|
| `lexer` | | 5,400 lines, almost clean |
| `parser` | with `intro/`, `ext/`, `pragmas/` | 19,600, almost clean |
| `sema2/syntax` | typed views of the syntax tree | 4,100, clean |
| `sema2/model` | types, classes, declarations | 6,900, clean |
| `sema2/storage` | the data behind the model | 8,400, clean |
| `sema2/context` | lookup, constant evaluation | 28,700, clean |
| `sema2/rules` | the language's rules | 103,100, clean from outside, too big inside |
| `mangling` | in `lower` today | 5,000 |
| `sema2/lower` | C++ to VIR | 26,100, clean |
| `driver`, `dump` | | 2,300 |

`vtest --check cxx-layering` holds sema2's part of this today.  The work, by value:
1. Split `rules`: class, template and declaration rules call each other in a
   circle.  Under way in 1662 and what follows it, not here.
2. Move mangling out of `lower`.  It needs the model and the context, and the
   vtable layout and linkage, which are `lower`'s: those two go below it.
3. The two tables `lexer` and `parser` share, each in the other's directory.

2 and 3 are one small pull request.  `model`, `storage` and `context` stay as they are.
(This step was to split `sema.h`; that goes with the old analysis.)

**LY8. `common` without `port`.**  15 includes and 3 uses of stdio, of three kinds:
- I/O, which moves to `port/`: `response-files` (reads files), the file writer in
  `buffer.h`, `cmdlib.h` (prints the option help), the message `fail.cpp` prints
  and the descriptors `scoped-cleanup.h` closes;
- locks: `fail.cpp`, `scoped-cleanup.h`, `intern.cpp`;
- memory, CRC and the cycle counter: `text-buffer.h` and `intern`.

The last two are not I/O and need a decision.  `intern.cpp` and `text-buffer.h` can
move to `port/` whole, or the part of `port/` they need (`crc32c.h`, `memory.h`,
`sync.h`) can go down.  `fail.cpp` is the hard one: everything calls it, it must
print, and it releases the mutexes the job holds; a function `port/` installs at
start-up is one way.  The identifier table and the text buffer are hot: measure
before and after.

Order: LY1-LY3 in any order, then LY4.  LY5-LY8 are
independent of each other; LY7 waits for 1656 and 1662.

## C++20 modules afterwards

Not a step.  What was measured (clang 18, x86-64, 2026-12-25): `sema.h` as a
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

Needed:
1. LY4's function argument (proposed), or the split of `translation_unit_run`.
2. LY8: where locks, memory reservation and CRC go.

## Status

LY0 done 2026-12-25.  The baseline starts with 36 lines: 24 `above` (15 of them
`common` on `port`, 4 `c` on `codegen`, 2 `rust` on `cplusplus`, and one each `pp` on
`c`, `codegen` on `driver`, `c` on `driver`), 9 `internal` (`driver` on 5
`ppdata-*.inc`, 3 on `ccint.h`, `codegen` on the assembler's `operand.h`) and 3 `io`.

LY1 done 2026-12-25: every object identical but `keywords.cpp`'s, which moved.  35
lines left in the baseline.

LY2 done 2026-12-25: `codegen` includes nothing of the driver's.  Five files took
`common/literal.h` through `driver.h` and now include it.  34 lines left.

# PLAN-header-units: each header analysed once per build, shared by every TU

Status: a plan (2026-11-30), steps HU0-HU7; nothing built.  Part of
`PLAN-build.md` step B5 (vbuild's shared state), chosen by the user over the
prefix fork of `PLAN-cxx-snapshot.md` (CS2-CS6).  Update a step's status in
section 5.

## 1. Why header units, and not a prefix

`bench/build/tu-overlap.py --units` (PLAN-build.md, Measurements) splits each
TU's preprocessed text into what it shares with other TUs, and with what
certainty:

| | prefix (vccd's snapshots) | header units | certain in all | work if shared |
|---|---|---|---|---|
| Stockfish, 23 TUs | 0.4% | 66.8% | 67.1% | 3.0x less |
| V8, 60 TUs | 17.9% | 54.5% or more | 72.4% | 3.6x less |

A *header unit* there is an `#include` whose expansion in the TU is the
header's standalone expansion (`#include "H"` alone, same options) less
nested headers the TU had already, at file scope, and which parses alone.
Prefix sharing needs two TUs to agree from their first token; idiomatic C++
(own header first) never does.  The prefix fork of PLAN-cxx-snapshot gets
around that by forcing one prefix on every TU, which gives the TU
`-include` meaning (headers it never included become visible); making that
transparent needs CS9, which is not built.  Header units keep each TU's own
include structure: the TU gets exactly the headers it includes.

What header units do not remove: the TU's own text, the instantiations its
code asks for, lowering and code generation.  PLAN-cxx-snapshot section 3.3
measured those on Stockfish: 3.9G for the `.cpp` files, 11.5G for lowering
and code generation, against 82.4G in all today; header units go after the
rest (the headers' preprocessing, parsing and analysis, and the
instantiations that depend only on headers).

## 2. What a header unit is here

- **Key:** (header file identity and contents, the job's options less its
  files, the values of the header's *macro inputs*).  Macro inputs are the
  macros the header's preprocessing tests or expands (`#if`, `#ifdef`,
  `defined`, expansion) that it did not define itself before the use; their
  values are compared at the `#include` in the TU.  Equal inputs mean equal
  expansion, less the nested headers the TU already has (guards): this is
  the runtime form of tu-overlap's check.
- **Content:** what the header's own text contributes: its tokens, its
  macros (exported, as textual inclusion does), its declarations and their
  analysis.  Nested headers are *other units it depends on*, not part of it:
  a unit is per header file, not per closure, so every entity exists in
  exactly one unit and composing units needs no merging of duplicate
  declarations (clang's local-submodule-visibility model, not its
  merge-redeclarations machinery that `doc/RESEARCH-compile-server.md` calls
  its most bug-prone).
- **Context:** a unit is analysed with the units of its own nested includes
  visible, in their order: the context it has standalone.  In a TU, more may
  be visible before it (other headers, the TU's own declarations).  That
  difference is the only way a unit can mean something else in the TU than
  textual inclusion would (an overload or specialization the TU declared
  earlier winning in the header's non-template code).  Each unit records the
  names its analysis looked up in an enclosing namespace scope (unqualified,
  qualified into a namespace, ADL's associated namespaces, the
  specializations it selected); when the TU composes the unit, a name of that
  set that has a declaration visible in the TU but not in the unit's context
  sends the unit back to textual inclusion (step HU5).  Detection that misses
  a path degrades to "this unit's meaning differs", so HU5 is validated on
  real projects against textual inclusion.
- **Variants:** the same header with other macro inputs is another unit.  A
  TU uses one variant of a header (guards), so variants never meet in one TU.
- **Fallback:** anything a unit cannot be (macro inputs differ from every
  cached variant and the budget says no new one, an include inside a block,
  a pragma state open at the include, a header that does not parse alone, a
  lookup conflict) is included textually, as today.  Fallback is per
  include, and everything after a fallback still composes units whose
  checks pass.

## 3. What the front end stores today, and what must change

From PLAN-cxx-snapshot section 2.3 (the inventory, read at 122c00874):

| state | today | for units |
|---|---|---|
| tokens, source files | per TU arrays, 32-bit locations in one space per TU | per unit token array and its file; a TU sees a unit's tokens through a (unit, index) reference or a location range assigned when composed |
| macros, identifiers | one table per TU; identifier numbers used by every phase | identifiers interned build-wide (one table shared by threads, as `vintern`); a unit's macros exported into the TU's macro table when composed (copy of the definitions, small) |
| parser's names, syntax tree | per TU; parse depends on which names are types and templates | per unit tree; the unit parses with its context's names (as analysis does) |
| types | hash-consed per TU | hash-consed build-wide (immutable records, a concurrent table), or per unit with a canonicalization map at compose time |
| entities (456 bytes each, the largest array) | written in place by nearly every rule: `defined`, completion, redeclaration chains | immutable after the unit is analysed; per-TU facts (a class completed later, a member definition needed, a redeclaration in the TU) in a TU overlay keyed by entity |
| `record_chains`, `mutable` caches | brought up to date by `const` readers | forced when a unit is frozen, so readers on many threads never write |
| instantiations | per TU; most of a TU's cost after its headers | a build-wide cache of specializations whose template and arguments come from units only (TU-independent by construction); the rest per TU |
| deferred end-of-TU work | drained once per TU | a unit keeps its pending work as data; each TU drains what its uses need (as the prefix does, PLAN-cxx-snapshot 3.3) |

Indices: today every reference is a 32-bit index into one per-TU array.  The
plan keeps 32-bit indices and gives each layer a range: unit layers are
numbered once per build, and a TU's own records start above the largest
unit's.  A reference is then valid in every TU that composes the unit.  This
is the refactor at the centre of the plan (HU3).

## 4. Questions answered by measurement first

1. How many distinct macro-input sets does each header have across a build?
   (If most headers have one, the key is cheap and variants rare.)
2. What share of a TU's front-end instructions is preprocessing and lexing,
   parsing, analysis of header declarations, header-only instantiations,
   and the TU's own work?  (Bounds each step's gain; the snapshot plan has
   Stockfish's whole-TU numbers.)
3. How large is a unit frozen (entities, types, tokens), and the sum over
   the units a V8 TU composes (memory budget, PLAN-build's store)?
4. How often would HU5's lookup check fire on Stockfish, json and V8?

## 5. Steps

### HU0. Measurements.  Status: partly (tu-overlap --units, 2026-11-30).
A driver option that reports per header instance its macro inputs and
values (`-fcxx-dump=header-inputs`), and a harness mode in tu-overlap.py
that groups them across a build: questions 1 and 3's token side.  Question 2
from `perf` with the front end's phase counters (`VPP_TIME`, vperf).
Verify: the inputs reported reproduce tu-overlap's header-unit verdicts
(equal inputs ⇔ equal expansion less guards) on Stockfish and the V8 sample.

### HU1. Preprocessed header units.  Status: not started.
The first layer, useful alone: a header's tokens (after macro replacement,
with the macros it defines) cached per key, build-wide, read-only, shared by
threads; a TU whose `#include` matches takes the cached tokens and macro
definitions instead of preprocessing the file.  No change to parser or
analysis: they see the same token stream.  Needs build-wide identifiers.
Verify: every object of the C++ suites (`bench/cxx-run.py -O 0123`,
`bench/cxx-sema.py --check`), Stockfish and json byte-identical with and
without the cache; `-MD` output unchanged (a unit's nested files are still
dependencies); under TSan with vbuild's in-process jobs.  Measure: the
preprocessing share it removes (question 2).

### HU2. Build-wide identifiers and types.  Status: not started.
Identifier numbers and hash-consed types shared by all TUs of a build
(concurrent insert, immutable records), so tokens and types of one unit mean
the same in every TU.  Verify: objects byte-identical; TSan.

### HU3. Layered storage.  Status: not started; the large step.
`owned_array` gains a base layer (immutable, shared) and an overlay (per TU)
with one index space (section 3); entities' in-place writes go to the
overlay through accessors.  Done container by container, each commit
keeping objects byte-identical, with an assertion build that traps a write
to a frozen layer.  Order: tokens and tree, names, types, entities, the
analysis' arrays, instantiations.

### HU4. Units analysed alone and composed.  Status: not started.
A unit is parsed and analysed in a context of its nested units, frozen, and
composed into a TU at its `#include`: its exported macros enter the TU's
table, its names the TU's lookup structures (by reference to the unit's
scopes, not by copy).  Pending work drained per TU on demand.  Verify: the
C++ suites and Stockfish with every eligible include composed: symbols and
sizes equal to textual inclusion (order may differ, as for the prefix:
PLAN-cxx-snapshot 3.2 #4), `bench` node count, json's tests.

### HU5. The lookup check.  Status: not started.
Each unit records the namespace-scope names and specializations its
analysis depended on; composing checks them against the TU's visible
declarations and falls back on a conflict.  Verify: `src/test/cxx/units/`
with one TU per way a unit can mean something else (an overload declared
before the include, a specialization, a using-directive, a macro that
changes a nested include) where the result must equal textual inclusion;
the suites and three projects with no unexpected fallback.

### HU6. Shared instantiations.  Status: not started.
Specializations whose template and arguments come from units only are
instantiated once per build and shared (immutable once complete); TUs ask
the cache before instantiating.  Verify: as HU4; measure the share of a TU's
instantiation work it removes.

### HU7. In vbuild.  Status: not started.
Units live in vbuild's process, shared by its in-process compile threads
(PLAN-build B3); the scheduler orders TUs so units are built once and used
while hot, and evicts by remaining reuse within the memory budget
(PLAN-build "Store and memory").  Later: frozen units written to `.vbuild/`
for reuse across runs (the arrays are position-independent; PLAN-cxx-snapshot
4.6).  Verify: PLAN-build's gate (cold build time vs ninja + clang, peak
memory) on Stockfish, then Skia and V8.

## 6. Risks

- **HU3 touches every part of the analysis**, which others change daily (the
  C++ front end is under active development by several sessions).  Each
  container's move must be a small commit with byte-identical objects, and
  coordinated.
- **Context sensitivity of C++ is wider than lookup:** two-phase lookup at
  instantiation, ADL into namespaces the TU added to, `#pragma` state,
  `[[deprecated]]`-style diagnostics that depend on what came before.  HU5's
  list is a start; real projects decide.
- **Memory:** every unit of a build resident at once may exceed the budget
  at V8 scale; eviction then costs a rebuild of the unit.
- **Diagnostics** a header emits are emitted once per unit, not per TU: the
  TU must replay them so that a build's messages are the same as today's.
- **Debug information** refers to the unit's declarations: per TU emission
  must be unchanged (`-g` objects compared).

## 7. Decisions for the user

- **D1. Order:** HU1 (preprocessing only) first, as a step that pays alone
  and proves build-wide sharing in vbuild's threads, or HU3 (layered
  storage) first, as the step everything after depends on?  Recommendation:
  HU0 and HU1 first; HU1 is small and its numbers say how much the later
  steps must deliver.
- **D2. Granularity:** a unit per header file (this plan; no merging), or per
  top-level include closure (fewer units, but duplicate declarations across
  units to merge)?  Recommendation: per file.
- **D3. What "verified" means:** objects byte-identical to textual inclusion
  where the order of declarations is unchanged (HU1, HU2, HU3), symbols and
  sizes equal plus the projects' own tests where composing changes the order
  (HU4 on).  As PLAN-cxx-snapshot D5.
- **D4. Coordination:** HU3 changes the front end's data model while other
  sessions work in it.  Who owns the C++ front end's storage during HU3?

## 8. Prior art

clang: precompiled headers, header units and `-fmodules` with local
submodule visibility (per-header visibility without merging), the
redeclaration merging of `ASTReader`; zapcc (a clang server caching
template instantiations across TUs); GCC's header units for C++20 modules;
Microsoft's header units (`/headerUnit`); `doc/RESEARCH-compile-server.md`
and `doc/RESEARCH-cplusplus.md` in this repository; PLAN-cxx-snapshot (the
prefix fork, whose CS2 stop and CS5 validation carry over).

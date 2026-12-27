# Review: the Rust front end (`src/frontend/rust/`), 2026-12-26

Read-only review of origin/main d471b866ae (#1720): 92 files, 65,088 lines.
Nothing was built or run; CONFIRMED means the cited lines were read,
SUSPECTED means the shape was read but no program was constructed.  Line
savings are estimates.  Paths are relative to `src/frontend/rust/`.

Two earlier reviews exist, made when the tree was 25,700 lines
(`doc/review-2026-12-24/rust.md`, ids RS-*, and
`doc/review-repo-2026-12-25/14-rust.md`).  This one rechecks their findings
and covers what is new since: the borrow checker (9,300 lines, never
reviewed), attributes, gates, lints, the newer-library support.

| Area | Lines |
|---|---|
| Lexer, parser, macros | 12,987 |
| Names, attributes, gates, lints, stability | 4,712 |
| Library text (`prelude.cpp`, `standard.cpp`) | 3,100 |
| Types, traits, checker, constants | 18,287 |
| Borrow checker (`flow`, `regions`, `loans`, `moves`, `lifetimes`, `outlives`) | 9,302 |
| Lowering, layout, evaluation, objects | 14,171 |
| `syntax.h`, `unit.*`, `compile.cpp` | 2,529 |

## Summary

The module is consistently written and keeps the house rules (no `?:`, no
globals, no allocating std containers, unsupported constructs refused with a
reason).  The borrow checker is one coherent model: a MIR-like flow graph,
location-insensitive outlives constraints, and three bitset dataflows; NLL
with liveness on variables.  Its problems are in how it is wired in.

Since the first reviews the tree grew 2.5 times and of about 45 earlier
findings 5 are fixed (own arena, the `OwnedArray` layering, the fixed-bucket
type table, the definitions lookup, RS-C5), 2 partly, the rest unchanged, and
five are worse (RS-O1, RS-O2/D2, RS-M1, RS-M2, RS-A7).  Everything structural
still follows from one decision: a body is checked once per instance and the
results are written into the one syntax tree.

What to do first, by payoff:

1. **One drop/move schedule (DUP-1, DUP-2, OWN-3).**  The borrow checker
   proves things about a drop order and a set of moves that the lowering
   computes again with different code, with a `VBUG` where they disagree and
   E0507/E0509 reported from both.  The flow graph's `Dead` and `Move` events
   are already the record; the lowering should read it.  About -270 lines,
   and it removes a class of accepted-but-miscompiled programs.
2. **Memoise trait answers and per-type facts (PERF-1, RS-P1, RS-P2).**
   `answer_for` only works inside a `match_impl`; `is_copy`,
   `has_destructor`, `signature_of`, `field_type` are recomputed per use, and
   the borrow checker now asks them per event.
3. **A scratch arena (MEM-1, MEM-2, M2, M3).**  `Pool` has no mark or release;
   inference variables, region lists, macro match events, discarded fragment
   trees and per-instance lowering records all stay for the whole crate.
   Three owners need one each: `Checker`, `RegionTable`, `Parser` (per
   expansion), plus `FunctionLowering`.
4. **One attribute table (D1, S1, P1, S4).**  An attribute is known in eight
   name-keyed places and costs about 300 string compares to parse; one row
   per attribute resolved once.  About -300 lines.
5. **Tokens (M1, P2, P3, P4).**  80-byte tokens kept for the whole compile,
   copied two to three times per macro fragment, with an unindexed
   `closing()` scan.
6. **Checker results out of the node, as one record (SIM-3, M5, OWN-1).**
   The cheap first step toward RS-A1: group the result fields so that a reset
   is one assignment and the writers are visible.

## Status of earlier findings

| Id | Now | Where |
|---|---|---|
| RS-A1 results in the tree, per instance | unchanged, more guards | 8-round loop `check.cpp:143-158`; 13 fields reset by hand `check-expressions.cpp:1287-1299`; pattern rewrite undone `check-patterns.cpp:578-595`; `is_stale` `constant.cpp:91,453,458,575` |
| RS-A2 check and lowering mutually recursive | unchanged | `program.h:490`, `evaluate.cpp:870-888` |
| RS-A3 one depth counter | partly fixed | own counters `program.h:748-750`; `depth` still shared by `program.cpp:240,600`, `traits.cpp:319-392,1231`, `constant.cpp:95,287,363`, `constness.cpp:114` |
| RS-A4 library by name | unchanged | `lower.cpp:363-366,427,706`, `program.cpp:89-162` |
| RS-A7 vendored tables | worse (three pinned tables, beside `--extern`) | `compile.cpp:35-64` |
| RS-A8 twins | unchanged, now a known gap | `traits.cpp:1416,1589-1590` |
| RS-A9 ownership errors in the lowering | half fixed | DUP-2 |
| RS-O1 three owners of a node | worse (four more writers) | OWN-1 |
| RS-O2 / RS-D2 context saved by hand | worse (about 20 writes of `Program::scope`) | `evaluate.cpp:725-745` omits `matching`; `check.cpp:1663-1682` omits `uses_parameter` |
| RS-O3 longjmp leak, `ContextScope` | unchanged | `compile.cpp:481-515`, `evaluate.cpp:117,383`, `lower.cpp:307,358` |
| RS-O4 source copied | unchanged | `unit.cpp:118-124` |
| RS-P1 method lookup | unchanged but for a head-type prefilter | `check-calls.cpp:223-302`, `traits.cpp:1172-1238` |
| RS-P2 nothing cached | unchanged | `program.cpp:952-964`, `layout.cpp:90-97`, `names.cpp:324-333`, `traits.cpp:1094-1109,277-297` |
| RS-P3 anonymous constants re-run | unchanged | `constant.cpp:741-800`, `evaluate.cpp:828-888` |
| RS-P4 `make_now` scans | unchanged | `evaluate.cpp:115-149` |
| RS-P5 type table buckets | fixed (`OwnedSet`, `types.h:484`) | `resolve(..)->has_unknown` still builds a type, `traits.cpp:1468,1568` |
| RS-P6 library parsed per crate | unchanged; the plan's `println!` is 0.64 s against rustc's 0.06 s | `compile.cpp:416-448` |
| RS-P7 `settle` re-solves all | unchanged | `check.cpp:2205-2307` |
| RS-P8 specialization pairwise | unchanged | `traits.cpp:1393-1414` |
| RS-M1 pool as scratch | worse | MEM-1 |
| RS-M2 fat nodes | worse (`Expression` about 464 bytes, was about 370) | `syntax.h` |
| RS-M3 a VIR context per nesting | unchanged | `lower.cpp:307,358` |
| RS-M4 static image scanned | unchanged | `object.cpp:157-167` |
| RS-D1 128-bit lowering | unchanged | `lower-wide.cpp` (276 lines) |
| RS-D3 own arena | fixed (`common::BlockArena`, `syntax.h:77-104`) | diagnostics still `dprintf`, `unit.cpp:234-276` |
| RS-D4 name loops | unchanged, 9 sites | D6 |
| RS-D5 two derive mechanisms | unchanged | `parse-derives.cpp:354-377`, `traits.cpp:1943-1960` |
| RS-C1 no stack guard in the lowering | unchanged | no `stack_guard` in `lower*.cpp`, `evaluate.cpp`, `layout.cpp` |
| RS-C2, RS-C3 | unchanged | `object.cpp:12-23`, `layout.cpp:635,663` |
| RS-C5 unused generic rejected | fixed | `check.cpp:2759-2761` |

## Duplication

**DUP-1 (high, CONFIRMED) The scope, temporary and drop schedule is written
twice.**  Borrow checker: `flow.cpp:1129-1160`, `1855-1906`, `1951-1991`.
Lowering: `lower-control.cpp:12-75`, `lower-drops.cpp`.  `extend_temporaries`
(`lower-drops.cpp:586`) is called by both to write `Expression::is_extended`.
A rule added to one side only gives accepted-but-miscompiled or
rejected-but-fine programs.  Fix: the lowering reads the flow's `Dead`
events.  About -150 lines.

**DUP-2 (high, CONFIRMED) "What moves" is decided by three walks; E0507 and
E0509 come from two phases.**  `CaptureWalk::value` in moves mode
(`check-closures.cpp:869-1005`), the flow's `Event::Move`
(`flow.cpp:1402-1405,2029-2032`), the lowering's `plan_moves`/`moved_from`
(`lower-drops.cpp:244-295`, `VBUG("a value moves that was not planned to")`
at `:292`).  The lowering still reports E0509 (`:160`) and E0507 (`:281`,
only if the VIR block is not terminated), per instance and for core.  Fix:
the lowering takes the moved places from the flow; delete the moves mode,
`MovedPlaces` (`checker.h:60-78`) and both errors.  About -120 lines.

**D1 (high, CONFIRMED) Attribute knowledge in eight name-keyed places.**
`place::rules`/`unruled` (`attributes.cpp:560-830`), `attribute_gates`
(`gates.cpp`), `hints`/`own_hints`/`core_hints` (`parse-items.cpp:216-317`),
the ladder in `Parser::attribute` (`parse-items.cpp:669-999`, 69 `is_named`
tests), string tests in `attributes.cpp:846-918,1099-1171`.  Fix: one row per
attribute {name, form, places, gate, effect}, the name resolved to a row
once, `attribute()` a switch on it.  About -250 to -350 lines.

**DUP-4 (medium, CONFIRMED) The region layout of a type in six recursions
that must agree on order.**  `count_of` `regions.cpp:22-62`, `add`
`:153-206`, `formed` `:2366-2437`, `components` `:2471-2517`, `relate`
`:2594-2741`, `dropped` `:2752-2839`.  Fix: one enumerator of a type's parts
`{type, first, count, variance}`.  About -150 lines.

**DUP-3 (medium, CONFIRMED) Four place representations, two `is_place`.**
`FlowPlace` (`flow.h:45-66`), `PlaceStep`/`Capture` (`types.h:125-151`), the
lowering's `Owned`; `check-closures.cpp:658` against `flow.cpp:438-451`; the
walk to a place's root four times (`loans.cpp:112`, `moves.cpp:499`,
`unused.cpp:75`, `flow.cpp:506`).  About -50 lines.

**DUP-5 (medium, CONFIRMED) Twenty-odd hand recursions over `Type`.**  Four
copies of "copy, map element, map arguments, make" (`types.cpp:338-388`,
`check.cpp:2549-2556`) and a family of predicates (`types.cpp:418`,
`traits.cpp:170-250,1465`, `check.cpp:636,1770,1964`,
`check-closures.cpp:1008`).  They disagree on whether a closure's captures
are parts of its type.  Fix: `TypeTable::rebuilt` and a `parts_of(t)` range.
About -60 lines.

**DUP-6 (medium, CONFIRMED) Three set types, five fixpoint loops.**
`BitTable` (`loans.cpp:35-81`), `PlaceSet` (`moves.cpp:26-49`),
`OwnedArray<bool>` (`unused.cpp:142-159`); only `moves.cpp:264-274` is a
worklist.  The list of analyses is written twice (`check.cpp:2416-2420`,
`flow.cpp:2584-2588`).  About -80 lines.

**DUP-7 (medium, CONFIRMED) "Open an impl's generics" with a manual scope
reset, seven times.**  `check.cpp:1085-1093`, `wellformed.cpp:594-610`,
`stricter.cpp:44-55,82`, `traits.cpp:1395-1412`, `overlaps.cpp`,
`specialized.cpp`; `Checker::open_impl` (`check.cpp:455`) is not used by
them.  One RAII class as `Checking` (`check.cpp:161-178`); about -60 lines
and it closes RS-D2.

**D3 (medium, CONFIRMED) Four derive walks.**  `equal_parts`, `order_parts`,
`clone_parts`, `format_parts` (`lower-calls.cpp:1048-1268`).  About -60
lines; RS-D5 (derives as generated impls only) removes them altogether.

**D2, D4, D5, D6 (medium, CONFIRMED) Small repeats.**  Five linear string
tables with five finders (`attributes.cpp:701`, `gates.cpp`,
`parse-items.cpp:194`, `lower-vectors.cpp:108`, `lints.cpp:67`); two cfg
predicate walkers (`attribute-arguments.cpp:162-208`,
`parse-items.cpp:1267-1356`); "copy the list plus one into the pool" ten
times, each leaving the old list behind (`attributes.cpp:920`,
`parse-items.cpp:359-380,795-839`, `lower.cpp:1019`); nine char-by-char name
loops because `ObjectUnit` takes `OwnedArray<char>` and not
`std::string_view`.  About -170 lines together.

**DUP-8 (low) Eleven full switches over expression kinds.**  After DUP-1 and
DUP-2 the flow graph replaces two of them; no generic visitor beyond that.

**D7, D8, D9, D10 (low).**  Collector member loops (`names.cpp:584-616,
752-771`); constant shapes switched on four times
(`lower-statics.cpp:259,349,503,559`); lang items looked up by `Name` and by
`const char *`; RS-D1.

## Simplicity

**SIM-1 (high, CONFIRMED) The graph builder runs the analyses.**
`FlowBuilder::closure` (`flow.cpp:1422`) builds a nested flow and
`run_closure` (`:2548-2602`) itself calls the five checks, saving six
`RegionTable` fields by hand and undoing the caller's `unit.quiet`; then it
re-points every `Local::place` of the outer graph.  Fix: `build_flow` returns
the closure bodies and `Checker::check_flow` drives them.

**S3 (high, CONFIRMED) `Parser` has about 50 mutable state fields**
(`parser.h:575-688`), many one-shot "the next X is" flags saved and restored
by hand (`parse-macros.cpp:691-745`, `parse-derives.cpp:370-373`).  Fix: a
small context struct passed by value to `type()`, `item()`, `pattern()`.

**S1, S2 (high, CONFIRMED) Two functions over 300 lines.**
`Parser::attribute` 329 (D1 fixes it); `FunctionLowering::intrinsic` 312
(`lower-calls.cpp:728-1042`): about 15 arms differ only in a VIR operation
or a helper's name, which belong in the `Intrinsic` row.  About -100 lines.

**SIM-2 (medium, CONFIRMED) `unit.quiet`, a diagnostics counter, is a
semantic switch.**  `TypeTable::erase` takes another path when it is non-zero
(`types.cpp:328`); 17 hand-written `++`/`--` pairs (`regions.cpp` 14,
`outlives.cpp` 8, `check.cpp` 6 occurrences).  Fix: an RAII `Hushed` and an
explicit `is_building_flow`.

**SIM-3 (medium, CONFIRMED) Flag protocols.**  `Function`: `checked_for`,
`is_flow_checked`, `has_checked_lifetimes`, `is_being_made`, `asked_by`.
`Type`: `is_revealing`, `hidden`/`unerased`, `asked_by`, `value`.
`ClosureType`: five.  `Program`: twelve (`is_for_any`, `takes_concrete`,
`names_missing`, `matching`, `revealing`, ...).  Most exist because results
live in the tree.  Cheapest step: one nested result struct per node, reset by
one assignment.

**SIM-4 (medium, CONFIRMED) `Checker` is two classes, `Program` a god
class.**  The item checks use none of the body state
(`checker.h:449-526`); `Program` has about 230 member functions and 30
mutable fields (`program.h:175-765`).  Fix: an `ItemChecker`, and a `Solver`
member for the trait solver's state.

**S4 (medium, CONFIRMED) Bools on every record.**  `Attributes` about 30
(`parser.h:78-153`): a bit set indexed by D1's row.  `Module` carries 12
crate-root fields on every module and block (`syntax.h:274-322`).

**S5 (medium, CONFIRMED) `parse-items.cpp` (4,008 lines) is five files** by
its own section marks: intrinsic names (18-211), attributes (213-1131), cfg
(1132-1403), generics and bounds (1470-1932), items.

**S6 (medium, CONFIRMED) 155 `in_core` tests and pinned library facts.**
`library_has` hard-codes libc's cfg names (`parse-items.cpp:1203-1222`),
`is_version_since` pins 97 and 49 (`:1227-1239`), `env!("STD_ENV_ARCH")`
(`parse-builtin-macros.cpp:295`).  Fix: a per-crate options record filled
once in `compile.cpp`.

**S7 (medium, CONFIRMED) `CrateLowering::run` drives the checker**
(`lower.cpp:816-944`): about 15 passes over the unit, each repeating
`!module->in_core`.

**SIM-5, SIM-6, S8 (low).**  `check_pattern` 239 lines interleaves three
syntax rewrites with typing; `checker.h:12` still says loans are not checked;
`evaluate.cpp` mixes `Program` and `CrateLowering` members.

## Performance

**PERF-1 (high, CONFIRMED) No memo across queries, and the borrow checker
asks per event.**  `answer_for` returns null unless `matching != 0`
(`traits.cpp:1490-1492`).  New callers: `is_copy` per use
(`flow.cpp:1402,2030`), `has_destructor` per loan/event conflict
(`loans.cpp:397,480`), `find_impl(Drop)` per adt per carrier
(`regions.cpp:2804`), `is_lang` by string scan (`traits.cpp:161-168`).  Fix:
a table keyed (trait, interned arguments) for types without unknowns or
parameters; an `optional<bool>` on `Type` for Copy and destructor, as
`needs_drop` has.

**P1 (high, CONFIRMED; cost not measured) About 300 string compares per
attribute.**  `Unit::is_named` is `strlen` + `memcmp` (`unit.cpp:51-56`),
258 call sites; an attribute falls through the ladder, then `is_hint`,
`gate_of`, `rule_of`.  Nearly every library item has `#[stable]` or
`#[inline]`, and the library is parsed on every compile.

**P2 (high, CONFIRMED) Macro fragments are parsed and copied repeatedly.**
`matched_tokens` parses each fragment into the pool, discards the tree and
copies the tokens (`parse-macros.cpp:691-745`); each failed rule repeats it
(`:1115-1165`); `expand` copies again (`:1086-1111`).  Fix: a match records
a token range.

**PERF-2 (medium, CONFIRMED) `LoanCheck::walk` is rounds x events x loans x
words.**  Three scans of all loans per event (`loans.cpp:649,702,718`), bit
rows allocated per block per round (`:676-687`), two heap arrays per
`conflicts` test (`:358-362`), round-robin solvers.

**PERF-3 (medium, CONFIRMED) The region graph is a flat, undeduplicated
list.**  `outlives` appends unchecked (`regions.cpp:2452-2460`); every
breadth-first step scans all constraints (`outlives.cpp:63-82,296-310`,
`loans.cpp:436-443`); the adjacency index is built and thrown away
(`loans.cpp:167-183`).

**PERF-4 (medium, CONFIRMED) `count_of` uncached, callers quadratic**
(`regions.cpp:605-616`, loops at `:2384,2423-2429,2483,2507,2553`);
`field()` re-converts syntax per access (`:640-662`).

**P3, P4 (medium, CONFIRMED) Token handling.**  `closing()` is a forward scan
(`parse-macros.cpp:16-26`, 43 call sites; nested items rescan their bodies
once per level); `advance()` copies an 80-byte token into `current`.

**P5 (medium, SUSPECTED) `resolve_imports` has no worklist**
(`names.cpp:900-921`): up to 2n+2 rounds over every import.

**P6 (medium, CONFIRMED) Linear lookups.**  `place_of_source`
(`unit.cpp:142-148`), `written_level` (`lints.cpp:76-93`; `stability.cpp`
already sorts), `next_pending` shifts the tail (`lower.cpp:779-792`),
`left_to_standard` scans all functions (`lower.cpp:247-258`), `lang_*` by
`strcmp` (`program.cpp:89-162`).

**PERF-5, P7 (low).**  `find_of_trait` runs `satisfies` before the cheaper
`is_in_scope` (`check-calls.cpp:286-289`); `intrinsic()` calls
`signature_of` up to three times.

## Memory

Estimated sizes (field counts, x86-64): `Token` 80, `MacroNode` 144,
`Expression` 464, `Pattern` 208, `Type` 230, `Function` 270, `Owned` 112,
`Local` 88.

**MEM-1 (high, CONFIRMED) RS-M1 with new contributors.**  `Type` is still the
record of every inference variable and parameter (`types.cpp:292-319`);
`Pool` has `make` and `list` only (`syntax.h:77-104`).  New per-query
allocations: `Answer::wanted` (`traits.cpp:1536`), a `GenericScope` per
`open_generics` (`program.cpp:840-851`), syntax nodes made per instance
check (`check-calls.cpp:109-135`, `check-patterns.cpp:292,604,620,673`),
13 pool sites per coverage query in `exhaustive.cpp`.

**M1 (high, CONFIRMED) 80-byte tokens kept for the whole compile**, the
library's included (`parse-items.cpp:3818-3834`) and every macro copy; the
cap of 2^22 expanded tokens is 335 MB for one copy.  Fix: a 16 to 24 byte
token with literal payloads in a side array.

**M2 (high, CONFIRMED) Macro matching garbage in the pool.**  A `MatchEvent`
per enter/iteration/leave, also for rules that fail
(`parse-macros.cpp:770-869`); discarded fragment trees; a `List<Match>` per
repetition round (`macros.cpp:248-269`).

**MEM-2 (medium, CONFIRMED) Borrow-check state half released.**  `Flow`,
`RegionTable` and the bitsets are locals; every region list goes to the unit
pool (31 sites in `regions.cpp`).  Fix: a pool owned by `RegionTable`.

**M3 (medium, CONFIRMED) Per-instance lowering records in the unit pool.**
`Owned`/`Rest` (`lower-drops.cpp:43,62,377`), argument lists per lowered call
(`lower-calls.cpp:215-253`); multiplied by instances.

**M4 (medium, CONFIRMED) Constants as patterns.**  One `Pattern` per element,
so a byte-string constant in a `match` costs 208 bytes per byte
(`evaluate.cpp:453-697`).

**M5 (medium, CONFIRMED) Result and cache fields on every `Expression`**
(about 200 of the 464 bytes, about 35 bools).

## Ownership

**OWN-1 (high, CONFIRMED) Writers per record.**

| Record | Checker | Borrow checker | Lowering |
|---|---|---|---|
| `Expression` | `type`, `adjusted`, `adjustment`, `callee`, `helpers`, `steps`, `local`, `constant`, `variant`, `known`, `peeled`, `calls_by`; also `kind` (`check-calls.cpp:141-146`) | `is_extended` (`flow.cpp:1863`) | `is_extended`, `may_keep`, `evaluated*` |
| `Pattern` | results; `kind`, `element`, `fields` rewritten and undone (`check-patterns.cpp:578-680`) | | `tried` (`lower-control.cpp:284-337`) |
| `Local` | `type` | `place`, `is_read`, `is_changed`, `is_reached` | `slot`, `length`, `slot_of`, `owned`, `owned_of` |
| `Function` | `checked_for`, `asked_by` | `is_flow_checked`, `has_checked_lifetimes` | `is_being_made` |
| `Type` | `hidden`, `unerased`, `is_revealing` | | `symbol`, `asked_by`, `value` |
| `Constant` | `bits`, `evaluation` | | `is_lowering`, `symbol` |

`CaptureWalk::value` mutates `e->adjustment` and restores it
(`check-closures.cpp:873-883,935-942`), also when the lowering calls it.
Fix for the lowering's part: a per-function local index and a `slots[]`
array in `FunctionLowering`; that also takes about 40 bytes off `Local`.

**O2 (high, CONFIRMED) `program.lowering` points at a temporary.**  Set in
`CrateLowering`'s constructor (`lower.h:55`), never cleared; the object at
`compile.cpp:503` is a temporary.  Two lines in a destructor.

**OWN-2 (medium, SUSPECTED) The once-only flow check can run on a mixed tree
and is never redone.**  `is_flow_checked` is set before the analyses
(`check.cpp:2434`); `build_flow` calls `types.erase`, which for an opaque
type runs a nested `Checker` over another instance, possibly of the same
function; the retry in `check_function` then skips the flow check.  Only a
recursive `-> impl Trait` function reaches it.  Fix: set the flag after the
analyses, and only when `f.checked_for == of`.

**OWN-3 (medium, CONFIRMED) Where language errors come from.**  Checker:
types, traits, exhaustiveness.  Borrow checker: E0381-E0384, E0499-E0509,
E0515, E0521, E0597, E0713, E0716, lifetimes; not for core.  Lowering,
still: E0507, E0509, E0493, E0080, E0793, E0277, E0512, E0733, E0391, per
lowered instance, so not for a body that is never lowered.

**O3 (medium, CONFIRMED) The longjmp path.**  `Unit` is on the stack
(`compile.cpp:481-515`); a `job_fail` or `VBUG` skips every destructor,
leaks the pool and leaves `vir::ContextScope` entered.

**O4 (medium, CONFIRMED) The tree holds one instance at a time, by call order
only** (`lower.cpp:999,1054`: "now, while the tree is this instance's").
Nothing asserts it.

**OWN-4, O5 (low, CONFIRMED) Save and restore by hand.**  The `quiet` pairs,
`scope = nullptr`, `meets_packed`, `instance`, `is_for_any`
(`lower.cpp:972-978,1041-1059,1098-1128`), the parser's streams and flags.
One scoped-restore template; about -30 lines.

**O6 (low, CONFIRMED) Well-known modules found by name after parsing**
(`compile.cpp:431-439`); `left_to_standard` matches functions by name across
crates (`lower.cpp:252-256`).

## Coverage

Read in full: both earlier reviews, the plan's known gaps, `syntax.h`,
`parser.h`, `unit.h`, `macros.h`, `lower.h`, `regions.h`, `flow.h`,
`program.h`, `checker.h`, `compile.cpp`, `loans.cpp`, `unreachable.cpp`.

Read in part (the cited ranges and around them): `parse-items.cpp`,
`attributes.cpp`, `attribute-arguments.cpp`, `gates.cpp`, `lexer.cpp`,
`parse-types.cpp`, `parse-macros.cpp`, `macros.cpp`, `parse-derives.cpp`,
`unit.cpp`, `names.cpp`, `lints.cpp`, `stability.cpp`, `unused.cpp`,
`check.cpp`, `traits.cpp`, `types.h/.cpp`, `program.cpp`, `flow.cpp`,
`regions.cpp` (about a third), `moves.cpp`, `outlives.cpp`,
`check-closures.cpp`, `check-expressions.cpp`, `check-patterns.cpp`,
`check-calls.cpp`, `constant.cpp`, `evaluate.cpp`, `layout.cpp`, `lower.cpp`,
`lower-calls.cpp`, `lower-control.cpp`, `lower-drops.cpp`,
`lower-statics.cpp`, `object.cpp`.

Grep and outline only, so without findings of their own: `check-control.cpp`,
`check-coroutines.cpp`, `check-lanes.cpp`, `constant-borrows.cpp`,
`constness.cpp`, `exhaustive.cpp`, `variances.cpp`, `auto-traits.cpp`,
`lower-wide.cpp`, `lower-vectors.cpp`, `lower-arithmetic.cpp`,
`lower-coroutines.cpp`, `lower-unwind.cpp`, `objects.cpp`, `mangle.cpp`,
`transmute.cpp`, and the middle of `regions.cpp` (syntax to regions,
signatures, proofs).

Not read: `parse-expressions.cpp`, `parse-format.cpp`,
`parse-attribute-macros.cpp`, `parse-contracts.cpp`, `parse-coroutines.cpp`,
`parse-assignments.cpp`, `features.*`, `testing.cpp`, `ambiguous.cpp`,
`lower-expressions.cpp`, `lower-atomics.cpp`, `lifetimes.cpp` beyond its
head, and the Rust text of `prelude.cpp` and `standard.cpp`.

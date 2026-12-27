# sema1 (old C++ semantic analysis) — review notes

Tree at 1a884b98a4. Paths are relative to the worktree. "sema1" is what
`doc/PLAN-sema2-migration.md` calls it: `src/frontend/cplusplus/sema/` plus its
lowering (`emit/`, `vir-build/`), its ABI code (`abi/`) and `sema.h`.

## Coverage

Read in full:
- `build/review/BRIEF.md`; `doc/PLAN-sema2-migration.md` lines 1-260 and 695-732; `doc/STATUS.md` 1-80
- `src/driver/job.cpp` 141-161 (`uses_sema2`)
- `src/frontend/cplusplus/driver/compile.cpp` 360-830, 985-1024, 1040-1351 (of 1,352)
- `src/include/frontend/cplusplus/sema/ambient.h` (88)
- `src/include/frontend/cplusplus/sema.h` 86-150, 440-460, 590-760, 1016-1560, 1600-1816, 3079-3200 (of 13,566)

Sampled (outline by `rg`, some bodies):
- `src/include/frontend/cplusplus/sema.h`: every top-level type, the members of `SemanticAnalysis` counted by pattern
- `src/include/frontend/cplusplus/sema/class.h` 60-130, `builtin-registry.h` 1-40
- `sema/entities.cpp` 235-305 (`share_from`), `sema/ext/clang/feature-checks.cpp` 1-60 and 300-400,
  `abi/itanium/mangling/expressions-written.cpp` 1400-1440, `emit/definitions.cpp` 1770-1800,
  `parser/ext/gnu/library-builtins.cpp` 20-52, `sema/declaration/namespace-definition.cpp` 455-469
- `src/scripts/data/sema2-port.tsv` (the function inventory: sizes of functions taken from it, not recounted)
- every `#include` across the sema1/sema2 boundary, both directions, by `rg`

Not read: the bodies of the 146,054 lines of `sema/` (137 files) apart from the samples above; `emit/`
(9,541), `vir-build/` (18,446), `abi/` (10,457), `dump/` (3,779) beyond greps; `semantic-views.inc`,
`syntax-views.inc`; `parse.h`, `cplusplus.h`, `syntax.h` beyond greps; `doc/PLAN-sema2.md`. Nothing
was built or run; record sizes are counted from the fields, not measured.

## State of the module (one paragraph)

sema1 and sema2 are two complete, disjoint C++ front-end back halves behind one parser. sema2
(178,573 lines, with its own lowering, mangler and vtable layout in `sema2/lower/`, 26,041 lines)
includes no header of sema1, `emit/`, `vir-build/`, `abi/` or `dump/`, and sema1 includes nothing of
sema2; the only code that touches both is `driver/compile.cpp`, which picks one per translation unit
and never runs both. `driver/job.cpp:146` sends a unit to sema2 only for C++20 and later, on Linux,
without `-g`, `-fcxx-prefix=` or `-fcxx-dump=`; everything else (older editions, every debug build,
`vbuild`'s prefixes, the claims of `cxx-sema` and `vref`, Windows and Apple) is still sema1. So sema1
is not a fallback: it is the production path for debug builds and three of five targets, and by the
"Switching" table it will be for months. What it shares with sema2 is the parser, the syntax tree and
seven small headers, shared with one owner each. What is duplicated is everything downstream of the
tree: 195k lines (sema1 with its lowering and ABI) against 178k. Within sema1 the structure is one
class, `SemanticAnalysis`, declared over 10,320 lines of `sema.h` with about 2,000 member functions,
196 `OwnedArray` members and 125 `bool` members, and 3,965 direct `entity_table[...]` accesses in
`sema/`. Those style and structure problems (raw `EntityIndex`, the god class, `.inc` tables, the
ambient thread-local, hand-saved members) all disappear with sema1 and are not listed one by one
below; only what costs something while it lives is.

## Q1. The migration as the code shows it

**Which path runs which analysis** (`src/driver/job.cpp:146-161`, `frontend/cplusplus/driver/compile.cpp:601-711`):

| Input | Analysis | Lowering |
|---|---|---|
| C++20 and later, Linux x86-64/arm64, no `-g`, no prefix, no dump | sema2 | `sema2/lower/` |
| C++98 to C++17 | sema1 | `emit/` + `vir-build/` + `abi/` |
| any edition with `-g` | sema1 (`old_for_debug_info`, compile.cpp:704) | same |
| `-fcxx-prefix=` (`vbuild`; `cplusplus_prefix_build`, `cplusplus_compile_with_prefix`, compile.cpp:1118-1318) | sema1; sema2 refuses (compile.cpp:615) | same |
| `-fcxx-dump=` (claims for `cxx-sema`, `sema2-claims`' reference side, `vref` bindings) | sema1 unless `-fsema2` is explicit | — |
| `--target` MSVC, MinGW, Darwin | sema1 | same |
| `-fsema2` / `-fno-sema2` | as said, the last wins | |

Neither path runs both. The only "both" is in tests (`vtest sema2-claims` compares the two
processes' claims).

**Across the boundary.** sema2 → sema1: nothing (no include, no call; `rg '#include' sema2` shows
only its own directories, `common/`, `port/`, `codegen/`, `frontend/c/`, `frontend/itanium/` and the
seven shared headers below). sema1 → sema2: nothing. Three couplings exist outside the two trees:
- the parser branches on which analysis will read its tree: 14 tests of `behavior.sema2` in ten
  parser files (see ARCHITECTURE);
- `sema/ext/clang/feature-checks.cpp` answers `__has_builtin` and friends for the preprocessor of
  both, with a `sema2` flag and a second not-had list (lines 204-228, 336);
- `sema/ext/gnu/builtin-registry.cpp` is in sema1's directory but its header is included by the
  parser.

**Shared through `src/include/frontend/cplusplus/`, one owner each (shared well):**
`cplusplus.h` (1,493), `parse.h` (2,161), `syntax.h` (1,655), `syntax-parts.h` (221), `owned.h`
(1,096), `optional.h` (254), `print.h` (77), `standard-iterator.h` (41), and the generated
`syntax-views.inc` (20,584). Also `include/frontend/itanium/` (the mangling letter tables and byte
writer), used by `abi/`, by `sema2/lower/mangling.cpp` and by C's `overloadable` mangler.

**Shared badly:** nothing is kept in step by hand as two copies of one header. The duplication is
whole subsystems written twice (see DUPLICATION): the two manglers share only the tables.

## Q2. What dies with sema1, and what does not

Dies (no user in `sema2/`, the parser, the lexer or the driver other than the sema1 branch):

| Path | Lines | Note |
|---|---:|---|
| `src/frontend/cplusplus/sema/` | 146,054 | except the three files in "does not die" |
| `src/frontend/cplusplus/vir-build/` | 18,446 | sema1's direct VIR builder |
| `src/frontend/cplusplus/abi/` | 10,457 | Itanium and Microsoft mangling and layout; all 15 files include `sema.h`. `doc/STATUS.md` lists it "in use" without saying it goes |
| `src/frontend/cplusplus/emit/` | 9,541 | |
| `src/include/frontend/cplusplus/sema.h` | 13,566 | |
| `src/include/frontend/cplusplus/semantic-views.inc` | 3,082 | |
| `src/include/frontend/cplusplus/sema/*.h` (31 files) | 3,775 | the typed handles over `entity_table` |
| `include/frontend/cplusplus/`: `basic-type.h`, `c-symbol-table.h`, `c-type-table.h`, `call-rules.h`, `class-struct-plan.h`, `constant-data.h`, `definition-policy.h`, `emission-worklist.h`, `emit-unit.h`, `lowering-failure.h`, `nothrow-inference.h`, `raw-object.h`, `string-literal-data.h`, `symbol-attributes.h`, `symbol-linkage.h`, `symbol-rules.h`, `symbol-visibility.h`, `typeinfo-plan.h`, `vtable-layout.h`, `stable-array.h`, `table-index.h`, `enum-array.h`, `flags.h`, `identifier-table.h` | about 2,000 | users are `emit/`, `vir-build/`, `sema.h` only (the last five only if nothing else picks them up) |
| `dump/analysis.cpp`, `dump/declarator-claims.h`, `dump/type-claims.h` | 2,057 | sema1's claims; sema2 has `Analysis::write_claims` |
| `driver/compile.cpp` 360-570, 658-711, 1040-1351 | about 560 | `UnitFrame`, the prefix build and share, the ambient binding |
| `src/test/cxx/ambient-analysis-test.cpp`, `src/scripts/sema2-port.py` and its 3,926-row `.tsv` | | |
| the 14 `behavior.sema2` branches in the parser | | the sema1 arm of each |

Total: about 205,000 lines.

Does NOT die, though it sits in or beside sema1:
- `sema/ext/clang/feature-checks.cpp` (about 400 lines) and `ext/clang/feature-checks.inc` (1,793):
  the preprocessor's `__has_*` answers for sema2 too (`cplusplus_feature_checks`, called from
  `driver/job.cpp:241`). It includes `sema.h` today.
- `sema/ext/gnu/builtin-registry.cpp` (293) with `builtin-registry.h`, `c-builtin-fold.h`,
  `c-front-end.h`, `c-headers.h`: the parser and lexer include them
  (`parser/expression/postfix-expression.cpp:28`, `parser/ext/gnu/library-builtins.cpp:17-20`,
  `lexer/floating-point-literal.cpp:12`).
- `cplusplus-internal.h` (430): despite its place it is the parser's and lexer's shared header (89
  of its includers are in `parser/` and `lexer/`); sema2 includes it once
  (`sema2/context/source.cpp:8`).
- `dump/dump.cpp`, `syntax.cpp`, `tokens.cpp`, `tree-check.h` (about 1,570): parser outputs. But
  `dump/dump.h:19` includes `sema.h`, so they compile against sema1 today.
- `-fcxx-prefix=` as a feature (`bin/vbuild/prefix.cpp`): its implementation dies; the feature has to
  be rebuilt on sema2 or dropped (KNOWN: "Switching" row).

## DUPLICATION

### [high] [CONFIRMED] The whole back half of the C++ front end exists twice, and both are production
`src/driver/job.cpp:146`. sema1 + `emit/` + `vir-build/` + `abi/` + `sema.h` is about 198,000 lines;
sema2 is 178,573. Every rule fixed after the fork has to be found in the other (the plan names PRs
1587 and 1594 as not yet carried over, `doc/PLAN-sema2-migration.md` end). The migration itself is
KNOWN; the finding is that the default switched (2026-12-24) with six "Switching" rows open, so the
tree now has two live compilers for one language instead of one live and one experimental. Smallest
fix: order the remaining rows by what retires sema1 from production, not by test counts: `-g`
(every debug build) and editions before C++20 first, since those two put most real compiles back on
sema1.

### [medium] [CONFIRMED] Two Itanium manglers, two vtable layouts, two claims writers
`abi/itanium/mangling/` (7,847 lines) against `sema2/lower/mangling*.cpp` (4,550);
`emit/vtable-layout.cpp` + `include/frontend/cplusplus/vtable-layout.h` against
`sema2/lower/vtable-layout.{h,cpp}` (546); `dump/analysis.cpp` + `declarator-claims.h` against
`sema2/context/claims.cpp`. Only the letter tables (`include/frontend/itanium/`) are shared. The
manglers already disagree in listed ways ("Wrong symbols", PLAN-sema2-migration.md). The mangler and
the vtable layout need nothing of an analysis but a read-only view of types and entities; they could
have been one library over an interface both analyses implement. Too late to merge; the fix is to
stop changing `abi/` except for bugs and record each such change in the plan as sema2 work.

### [low] [CONFIRMED] The list of std functions treated as builtins is written twice in sema1
`sema/ext/gnu/library-builtins.cpp:2636` and `sema/expression/constant-evaluation.cpp:9419` each
spell `"move", "move_if_noexcept", "forward", "forward_like", "as_const"`. A name added to one is
typed but not constant-evaluated, or the reverse. One `constexpr` array. (Dies with sema1; listed
because it is a behaviour list.)

## ARCHITECTURE

### [high] [CONFIRMED] `-g` changes which front end compiles the file
`src/driver/job.cpp:149` (`!debug`), `frontend/cplusplus/driver/compile.cpp:704`. A debug build and a
release build of the same C++20 source go through different analyses, different manglers and
different `__has_builtin` answers (`feature-checks.cpp:226`: the not-had list depends on `b.sema2`,
so headers can preprocess differently). Harm: a program can compile without `-g` and be refused with
it, or the reverse; objects built with and without `-g` and linked together can disagree on a symbol
where the two manglers differ (the plan's "Wrong symbols" list: closure names `$_0` against
`UlvE0_`, names through alias templates); a bug seen in release cannot be assumed to reproduce in the
debug build. Smallest fix: debug information in sema2's lowering is the first "Switching" row to do;
until then say in `--help` and `STATUS.md` that `-g` selects the old analysis (today only a closing
note after an error says so). KNOWN as a row of "Switching"; the mixed-link consequence is not
recorded.

### [medium] [CONFIRMED] The parser builds a different tree depending on which analysis will read it
14 tests of `tokens.files.behavior.sema2` in `parser/declaration/attribute-specifier.cpp:64,78,92`,
`simple-declaration.cpp:216,431`, `decl-specifier.cpp:908`, `parameter-declaration-clause.cpp:168`,
`using-declaration.cpp:29`, `structured-binding.cpp:110`, `enum-specifier.cpp:93`,
`expression/lambda-expression.cpp:338`, `statement/statement.cpp:197,263`,
`statement/ambiguity-resolution.cpp`. The parser is the one module both share, and it is no longer
one parser: a parse fix has to be checked under both settings, and "shared syntax tree" is not quite
true. Smallest fix: none worth doing in sema1; when sema1 goes, delete the sema1 arm of each in the
same commit and remove `behavior.sema2`. List them in the plan's "Switching" section so they are not
forgotten.

### [medium] [CONFIRMED] Code both analyses need lives inside sema1's directory and includes `sema.h`
`sema/ext/clang/feature-checks.cpp:29-35` (the preprocessor's feature answers, for sema2 too) and
`sema/ext/gnu/builtin-registry.cpp` (used by the parser; its header's comment at
`include/frontend/cplusplus/builtin-registry.h:5` names `parser/ext/gnu/builtin-registry.cpp`, which
does not exist). `dump/dump.h:19` includes `sema.h` for the token and syntax dumps as well. Harm:
deleting `sema/` breaks the preprocessor and parser; `sema.h` (13,566 lines) is parsed by files that
use none of it. Smallest fix: move the two files to `frontend/cplusplus/ext/` (which already holds
`feature-checks.inc`), drop their `sema.h` include, and split `dump.h` so only `analysis.cpp` sees
`sema.h`. KNOWN in one line of "Switching" ("Nothing outside `sema/` includes its headers").

### [medium] [CONFIRMED] The mangler does a name lookup of its own by scanning every entity
`abi/itanium/mangling/expressions-written.cpp:1414-1432`: when `constraint_qualifier` does not find
the first name of a qualified name, the mangler walks the whole `entity_table` for a namespace of
that identifier and takes it if exactly one exists anywhere in the unit. A fact the analysis knew
when it analysed the expression (which namespace the name denoted) is guessed afterwards by global
uniqueness; a second namespace of that name anywhere (`detail` is the usual one) changes the symbol
to "not mangled". It is also a linear scan, n = entities of the unit (over a million in a large one
by `sema.h:1225`), per such name. Smallest fix: record the resolved scope on the node when the
default argument is analysed. Low value in sema1; check that `sema2/lower/mangling-expression.cpp`
does not carry the same guess over (SUSPECTED there: not read).

### [low] [CONFIRMED] One attribute bit means two things
`include/frontend/cplusplus/sema.h` near 605: `gnu_type_visibility_default = GnuFlag::CoroutineBuiltin`
("A class has no use for the coroutine builtin's bit, which it shares"). `GnuFlag` is a `uint64_t`
whose highest value is `1ull << 48`, so 15 bits are free. The one reader outside the attribute code (`vir-build/call.cpp:132`) tests a function, so nothing is wrong today; any new code that tests
`GnuFlag::CoroutineBuiltin` without first checking the entity's kind reads a class's type visibility.
Smallest fix: give it bit 49.

### [low] [CONFIRMED] Dead switches
- `frontend/cplusplus/driver/compile.cpp:679`: `getenv("VCC_FREEZE_TEST")` freezes the prefix tables
  in the `-fcxx-prefix=` path. No test, script or CI file names it, and `AGENTS.md` says nothing is
  read from the environment. Delete.
- `compile.cpp:800`: `-fno-cxx-prefix-lazy` is parsed; nothing outside this file and a comment in
  `sema.h:3188` mentions it (no test, `bin/vbuild/prefix.cpp` does not pass it). Delete, or test it.

### [low] [CONFIRMED] `AGENTS.md` describes a front end that is gone
It names `frontend/cplusplus/lower/` ("the lowering to C's AST is `lower/`") and `bench/*.py`
harnesses; the tree has `emit/` + `vir-build/` and `src/scripts/` + `vtest`. It does not mention
`sema2/` at all, nor that `abi/` belongs to sema1 only.

### No special cases for real projects
`rg` for Skia, `SK_`, V8, `v8::`, Stockfish, abseil, Highway, OpenTTD, libstdc++ and friends over
`sema/`, `emit/`, `vir-build/`, `abi/` and the headers finds them in comments only, as the example a
rule was written for (`template/template-argument.cpp:1410`, `partial-ordering.cpp:463`, ...). The
names compared as strings are the standard's or clang's own special names (`initializer_list`,
`strong_ordering`, `type_info`, `source_location`'s `_M_line`, `addressof`, `coroutine_handle`,
`allocator::allocate`), each checked with its `std` scope. No finding.

### Largest files and functions

| File | Lines |
|---|---:|
| `include/frontend/cplusplus/sema.h` (class `SemanticAnalysis`: lines 3079-13399) | 13,566 |
| `sema/expression/constant-evaluation.cpp` | 12,761 |
| `sema/class/class-specifier.cpp` | 5,893 |
| `sema/class/constructor.cpp` | 5,331 |
| `sema/expression/postfix-expression.cpp` | 5,281 |
| `sema/declaration/initializer.cpp` | 3,849 |
| `sema/template/specializations.cpp` | 3,515 |
| `sema/declaration/simple-declaration.cpp` | 3,124 |
| `sema/instantiation.cpp` | 2,956 |
| `sema/template/declared-templates.cpp` | 2,876 |
| `sema/template/template-argument.cpp` | 2,738 |

| Function (lines from `src/scripts/data/sema2-port.tsv`) | Lines |
|---|---:|
| `SemanticAnalysis::evaluate_node` (constant-evaluation.cpp) | 2,040 |
| `SemanticAnalysis::declare_with_initializer` (simple-declaration.cpp) | 1,496 |
| `SemanticAnalysis::evaluate_object` (constant-evaluation.cpp) | 1,474 |
| `SemanticAnalysis::class_definition_body` (class-specifier.cpp) | 1,322 |
| `SemanticAnalysis::decl_specifier_seq` (decl-specifier.cpp) | 1,161 |
| `SemanticAnalysis::member_declarator` (class-specifier.cpp) | 1,010 |
| `codegen::virbuild::Emitter::builtin` (vir-build/builtin.cpp) | 953 |
| `SemanticAnalysis::ranked_function` (overload-resolution.cpp) | 946 |
| `SemanticAnalysis::ctor_initializer` (constructor.cpp) | 939 |
| `SemanticAnalysis::new_expression` (new-expression.cpp) | 935 |
| `SemanticAnalysis::overloaded_operator` (operator-candidates.cpp) | 887 |
| `SemanticAnalysis::deduce_type` (argument-deduction.cpp) | 839 |
| `SemanticAnalysis::share_from` (entities.cpp) | 532 |

31 functions are over 500 lines. The plan's own measure: 934 functions (96,899 lines) form one call
cycle and 507 of 537 used members of `SemanticAnalysis` are used by more than one package. KNOWN
(PLAN-sema2-migration.md, "The inventory"); all of it dies with sema1.

## OWNERSHIP

### [high] [SUSPECTED] In prefix mode, reading an entity through a non-const path forks the record
`include/frontend/cplusplus/sema.h:1632-1652`. With a shared prefix (`-fcxx-prefix=`, `vbuild`),
`Entities::operator[](EntityIndex)` non-const returns `edit_frozen(e)` for any prefix entity: it
copies the record into `overlay_entities` on first touch, whether the caller writes or only reads.
The const overload returns the overlay copy if one exists, else the base record. Two consequences:
(1) a `const Entity &` taken before the first non-const access to the same entity keeps pointing at
the frozen base record, and misses every later write through the overlay; with 3,965
`entity_table[...]` sites in `sema/`, mixed const and non-const, such pairs are likely; (2) every
read in a non-const member function copies about 120 bytes, so the overlay grows with what the unit
reads of the prefix, not with what it changes (PERF and MEMORY of the prefix path, which exists to
save both). What would settle it: `mutated_entity_count()` against the number of entities whose
bytes differ from the base on a Stockfish or Skia unit, and a debug check in the const overload's
callers. Smallest fix: make reads go through `std::as_const` by giving `Entities` an explicit
`edit(EntityIndex)` for writes and a const-only `operator[]`; too wide for sema1's remaining life
unless prefix mode stays in use, in which case it is worth it. Applies only to `-fcxx-prefix=`.

### [medium] [CONFIRMED] `share_from` copies the analysis member by member, by hand
`sema/entities.cpp:235-767` (532 lines, 217 `share_from`/`clone_from` lines) against a class with
196 `OwnedArray` members and 125 flags. A member added to `SemanticAnalysis` and not added here is
silently empty in every unit compiled with a prefix and correct without one; nothing checks the
list (no `sizeof` assertion, no generated list; the comment at 237-241 is the contract). Smallest
fix for the months it lives: a `static_assert(sizeof(SemanticAnalysis) == N)` beside `share_from`
with a comment to update both, so that adding a member fails the build until someone decides.

### [medium] [CONFIRMED] All but three tables are cloned per unit, not shared
Same function: only `type_table`, `entity_table` and `semantics` use `share_from` (base pages read
in place); `declared_names`, `expressions`, `class_members`, `declarations`, the vtable arrays and
about 200 more are `clone_from`, a full copy per translation unit of data the unit mostly never
writes. n is the prefix's size (the standard library plus a project's common headers), paid once per
unit. Stated here as OWNERSHIP because the shared and the copied tables index each other: the design
depends on every index into a cloned table staying valid in the clone, which holds only while no
table is compacted or reordered after the prefix ends.

### [low] [CONFIRMED] The ambient analysis pointer is restored by the caller, not by its scope
`include/frontend/cplusplus/sema/ambient.h:74-86`: `AnalysisBoundary::with` sets a `thread_local`
and resets it on normal return only; after `vjob_fail`'s `longjmp` it stays set until
`driver/job.cpp:1220-1259` restores the saved value. That is done and checked (`VCHECK` at 1231,
1259) for the two job entry points. `cplusplus_prefix_build` (compile.cpp:1168) is reached through
the same job path, so it is covered; any new entry point (a tool that calls `cplusplus_compile`
outside `job.cpp`) is not. Dies with sema1.

### Not listed
Hand-saved members (`saved_x = x; ...; x = saved_x`: 72 restore assignments in `sema/`, 18 of them
in constant-evaluation.cpp), the 31 `mutable` members used as lazily built indexes, raw
`EntityIndex` (198 mentions in `sema.h`, 182 in `abi/`, 138 in `emit/`), and the rule at
`sema.h:733` that a reference to `details()` must not be held across a write. All are properties of
the `SemanticAnalysis` design and go with it (`EntityIndex` is KNOWN: the plan's typed handles).

## PERF

### [medium] [CONFIRMED] Instructions: sema2 is not yet faster than what it replaces
KNOWN, `doc/PLAN-sema2-migration.md` "Switching": Skia's files 1,209 G instructions in sema2 against
1,103 G in sema1. Listed because it bounds how long sema1 stays the faster path for `vbuild`.

### [low] [CONFIRMED] Handle accessors load a thread-local per call
`include/frontend/cplusplus/sema/class.h` has 40 calls of `current_analysis()` (a TLS load and a
null check each), `declared.h` 11, `scope.h` 7; a loop such as `for (Base b : c.bases())` with
`b.access()`, `b.type()`, `b.is_virtual()` loads it three times per element. n = handle accessor
calls, in every hot loop over members and bases. Dies with sema1; not worth changing.

### [low] [CONFIRMED] Names interned on every call
`sema/class/defaulted-comparison.cpp:551,697`, `expression/postfix-expression.cpp:325,337`,
`statement/iteration-statement.cpp:396`: `tokens.files.identifiers.intern("strong_ordering", 15)`
and similar hash the literal at each use, and `SemanticAnalysis::named`
(`declaration/namespace-definition.cpp:459`) does a `strlen` and `memcmp` per query. n = uses of
`<=>`, `typeid`, range-for. Small; dies with sema1.

## MEMORY

### [medium] [CONFIRMED] `Entity` is about 120 bytes and there are over a million per large unit
`include/frontend/cplusplus/sema.h:1072-1490`. Counted from the fields: 19 scalar members (104
bytes with padding) plus 75 one-bit flags (10 bytes) gives 120 bytes; there is no `static_assert`
on its size (there is one for `SemanticNode` == 36 and `ConstantValue` == 64). The comment at 1225
says a unit has more than a million records, so 120 MB and up for entities alone, before
`EntityDetails`. One record type serves 16 kinds, including four that are "not an entity"
(`DependentMember`, `TypeTransformation`, `DependentValue`, `DependentWritten`) and `BlockScope`:
a block scope carries `exceptions`, `gnu_flags`, `abi_tag`, `member_cv` and 70 flags it cannot use.
`doc/RESEARCH-cxx-memory.md` (named in `AGENTS.md` for this, "splitting `entity`") is no longer in
`doc/`. Smallest fix while it lives: none; add the `static_assert` so it does not grow unnoticed.

### [medium] [SUSPECTED] `EntityDetails` is "rarely set" by its comment but holds what every class and field sets
`sema.h:729-1016`: about 75 members (18 `EntityIndex`, six `uint64_t`, some 25 `uint32_t`), so
roughly 350 bytes, allocated whole on the first write of any one member. The comment says under 2%
of records set any one of them, but `offset`, `size`, `data_size`, `alignment`, `first_base` and
`vtable_slot` are layout facts of every non-static data member and every complete class, and
`first_constructor`/`destructor` of every class with a special member. If so, each field of each
instantiated class costs 120 + 350 bytes. What would settle it: `detail_records.size()` against
`records.size()` on a libc++-heavy unit. Dies with sema1; it matters only for the "peak memory at
most sema1's" switching criterion, which compares sema2 against this.

### [low] [CONFIRMED] `SemanticAnalysis` keeps 196 growable arrays for the life of the unit
None is released before lowering ends (the object lives in `analyse_translation_unit`'s frame,
compile.cpp:658, until after `emit_translation_unit`). With a prefix each is also cloned per unit
(see OWNERSHIP). Dies with sema1.

## BUGS

None confirmed by reading. Two places to look if symptoms appear:
- the prefix overlay aliasing above (OWNERSHIP, first finding);
- `gnu_type_visibility_default` sharing `GnuFlag::CoroutineBuiltin` (ARCHITECTURE).

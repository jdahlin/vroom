# sema2 core (lower/, context/, storage/, model/, syntax/, top) — review notes

Paths below are relative to `src/frontend/cplusplus/sema2/` unless they start with `src/` or `doc/`.

## Coverage

Read in full: `sema2.cpp` (139), `sema2.h` (58), `README.md`, `storage/storage.h` (1489),
`storage/table.h` (152), `storage/type-interner.h` (211), `storage/name-index.h` (112),
`storage/invariants.cpp` (144), `storage/specialization-keys.cpp` (147, from line 40),
`model/index.h` (195), `model/handle.h` (63), `model/index-map.h` (104), `model/location.h`,
`context/context.h` (2274), `context/context.cpp` (2896), `context/restore.h` (56),
`context/vtable-slots.cpp` (107), `context/staged-node.h` (32), `context/specializations.h` (89),
`context/evaluation/memory.h` (342), `context/evaluation/memory.cpp` (94),
`context/closures.cpp` (lines 150-351), `context/statistics.cpp` (140),
`lower/back-end.h` (360), `lower/linkage.cpp` (206), `lower/linkage.h`,
`lower/bit-field-units.h`, `lower/vtable-layout.h` (171).

Sampled: `lower/lowering.h` (1603: first 520 lines, every state member), `lower/lowering.cpp`
(4049: translation_unit, begin_function, vtable/VTT call sites, share_common, bit_field_unit),
`lower/statements.cpp`, `lower/initialization.cpp`, `lower/exceptions.cpp`,
`lower/virtual-tables.cpp`, `lower/constants.cpp`, `lower/objects.cpp` (passed_as, fields_of),
`lower/mangling.cpp` (closure and unnamed type names), `lower/back-end.cpp` (first 200 lines),
`lower/bit-field-units.cpp` (first 80), `lower/musttail.cpp`, `storage/model.cpp` (4922: bases,
member initializers, friends only), `model/type.h`, `model/function.h`, `model/template.h`,
`model/class.h` (the record-shaped structs), `context/expression-nodes.h` (first 80),
`context/evaluation/object.cpp` and `allocation.cpp` (the `part_ended` callers),
`syntax/syntax.h` (3717: head and function sizes), `src/include/frontend/cplusplus/owned.h`
(OwnedArray, Scratch), `src/common/fail.cpp`.

Not read: `lower/` builtins, vectors, x86-builtins, wide*, extended-floating, half-values,
complex, atomic-*, inline-assembly, new-delete, member-pointers, named-return, coroutine-builtins,
static-storage, thread-storage, type-information, visibility, mangling-expression/-value/
-condition/-operations, vtable-layout.cpp; `context/evaluation/` except memory and the two call
sites; `context/` diagnostics, source, equivalence, written-signature, expression-printer,
class-layout, microsoft-layout, class.cpp, function.cpp, template.cpp, overriders, unexpanded,
encodable, exception-specification, claims, arithmetic; most of `storage/model.cpp` and
`model-inline.h`; most of `model/`; `rules/` (other reviewers; grepped only for callers).

Docs: `doc/PLAN-sema2.md` (Why, Layers, How the code reads, Types, Records, Context, Scoped
state, Lowering, Measurements), `doc/PLAN-sema2-migration.md` (Decisions repeated, Switching),
`doc/STYLE-sema.md` (headings only).

## State of the module

The storage layer is the most disciplined part of the tree I read: typed indexes that only a
table can make, records that are trivially copyable with compile-time checks, no thread-locals
or globals, everything owned by one `Analysis::State` and gone at its destructor, no `.inc` of
its own, no allocating containers, no `?:`. Tables are plain `malloc` arrays that double
(no large reservations). The weak parts are above it. `Context` is one class of 1,851 lines with
55 arrays, about 76 scalar state fields and 17 friends, and it answers many questions by a linear
scan of one of those arrays. `Lowering` is one class of 1,501 header lines implemented across 25
files, with per-function state reset by hand in two places, and several of its lookups are linear
or rebuild a whole layout per query. `lower/` lowers function bodies to VIR through
`codegen/gen.h` and symbols/data through the C front end's symbol table (`cc::ast_builder_*`);
it reads none of `emit/` or `vir-build/` and repeats them in full (known: they die with sema1).
The largest risk for a long-lived process is not inside the module: every table is heap memory
freed by a destructor, and the one failure path is a `longjmp`.

## DUPLICATION

### [high] [CONFIRMED] Language-neutral lowering is written a third time inside the C++ front end
`lower/wide.cpp` (680), `wide-builtins.cpp` (653), `extended-floating.cpp` (695),
`half-values.cpp` (228), `complex.cpp` (535), `atomic-operations.cpp` (716), `atomic-values.cpp`
(395), `vectors.cpp` (1726), `x86-builtins.cpp` (876), `inline-assembly.cpp` (758),
`bit-field-units.cpp` (250), `bit-cast.cpp` (86): about 7.6k lines that implement C-level
semantics (`__int128`, x87 and binary128, `_Float16`, `_Complex`, `_Atomic`, GNU vectors, x86
builtins, asm statements, bit-field access units). The C walker (`src/codegen/walk/`) has all of
these, and sema1's `vir-build/` has them again (`wide.cpp` 990, `vectors.cpp` 1194,
`x86-builtins.cpp` 843, `atomic-builtins.cpp` 756, `inline-asm.cpp` 604). Removing sema1 removes
one copy, and two remain (C walker and `sema2/lower`). Harm: every fix to, say, x87 conversion or
an atomic sequence is made twice with different helper names. Smallest fix: the neutral pieces
move under `codegen/gen/` as functions over `gen::FunctionBuilder` taking sizes/scalars, called
by both front ends; start with `bit-field-units` and `wide`, which need nothing of the model but
a size. Partly KNOWN as direction (`doc/PLAN-cxx-vir.md`, "shared, front-end-neutral building
library"), not as a list.

### [medium] [CONFIRMED] sema2/lower vs emit/ + vir-build/ + the old mangler: what dies with sema1
`lower/mangling*.cpp` (4,550 lines) against `abi/itanium/mangling/` (9,230 with the rest of
`abi/`); `lower/vtable-layout.cpp` (546) against `emit/vtable-layout.cpp` (519);
`lower/virtual-tables.cpp` against `emit/vtables.cpp`; `lower/visibility.cpp` against
`emit/symbol-visibility.cpp`; `lower/linkage.cpp` against `emit/symbol-linkage.cpp`;
`lower/static-storage.cpp` (729) against `emit/static-storage.cpp` (636);
`lower/type-information.cpp` against `emit/typeinfo.cpp`. KNOWN: `doc/PLAN-sema2.md` "Lowering",
`doc/PLAN-sema2-migration.md` "Switching". The only shared layer is
`src/include/frontend/itanium/` and `codegen/gen.h`. Nothing to do but delete at the switch;
`doc/PLAN-sema2-migration.md` already lists PRs 1587 and 1594 as fixes to carry over.

### [low] [CONFIRMED] Five hand-written open-addressing tables
`storage/type-interner.h:40` (intern/place/grow), `storage/name-index.h:22` (`RegionNames`),
`model/index-map.h:20` (`IndexMap`), `model/index-set.h:18` (`IndexSet`),
`storage/specialization-keys.cpp:66` (chained). Four of them repeat the same probe, the same
3/4 load test and the same grow-and-reinsert loop ("as NameIndex" in each header). Harm: a fix
to growth or hashing is made four times. Smallest fix: `RegionNames` and `IndexSet` as
`IndexMap` instances (their keys are one or two index numbers already).

### [low] [CONFIRMED] Three walks of a scope's hidden list that differ in one test
`context/context.cpp:951` (`hidden_friend`), `:974` (`hidden_template`), `:989`
(`hidden_variable`): the same loop with a different predicate. See PERF for why the loop itself
should change; one walker over the name's chain serves all three.

### [low] [CONFIRMED] Template parameter runs copied four times
`context/context.cpp:1416`, `:1436`, `:1508`, `:1726`: the same "append each parameter, remember
first" loop in `declare_template`, `declare_hidden_template`, `declare_partial_specialization`,
`replace_template_parameters`. Smallest fix: one private `Context::keep_parameters(frame)`.

## ARCHITECTURE

Largest files:

| lines | file |
|---|---|
| 4922 | `storage/model.cpp` (every handle's accessors) |
| 4049 | `lower/lowering.cpp` |
| 3717 | `syntax/syntax.h` (a header) |
| 2896 | `context/context.cpp` |
| 2657 | `lower/mangling.cpp` |
| 2274 | `context/context.h` |
| 1726 | `lower/vectors.cpp` |
| 1603 | `lower/lowering.h` |
| 1503 | `context/evaluation/object.cpp` |
| 1489 | `storage/storage.h` |
| 1353 | `context/expression-nodes.h` |
| 1336 | `lower/builtins.cpp` |

Largest classes and functions (body lines):

| lines | where |
|---|---|
| 1851 | `context/context.h:150` `class Context` |
| 1501 | `lower/lowering.h:100` `class Lowering` |
| 605 | `context/evaluation/evaluator.h:149` `class Evaluator` |
| 407 | `context/expression-printer.cpp:240` `ExpressionPrinter::print_written` |
| 303 | `lower/builtins.cpp:1031` (a `Lowering` builtin dispatcher) |
| 296 | `lower/mangling-expression.cpp:862` `Mangler::expression` |
| 242 | `context/evaluation/expression.cpp:536` `Evaluator::node` |
| 219 | `context/equivalence.cpp:213` `equivalent(Expression, Expression)` |
| 202 | `context/exception-specification.cpp:248` `Effects::operand_effects` |
| 199 | `context/evaluation/expression.cpp:82` `Evaluator::conversion` |
| 198 | `lower/wide.cpp:480` `Lowering::wide_value` |
| 183 | `lower/mangling.cpp:2406` `Mangler::compound_type` |
| 179 | `lower/lowering.cpp:3303` `Lowering::address` |
| 164 | `lower/lowering.cpp:480` `Lowering::function` |

### [high] [CONFIRMED] `Context` is a god object: 55 arrays, ~76 state fields, 17 friends, 71 hand assignments from rules
`context/context.h:149-2001`. Counted: 55 `OwnedArray` members, about 76 scalar or `Optional`
state members, 17 `friend class` lines (`:1862-1877`, `:1948`). It holds the storage, the model's
constructors, the analysis position, the access-check queue, guides, alias guides, lambdas,
coroutines, VLA bounds, immediate invocations, module state, builtin tables, symbol numbering
for the lowering, and refused names. `doc/PLAN-sema2.md` "Context" says the parts "stay one
class until a rule needs them apart"; that point has passed. Harm: every rule can read and write
every piece of state (rules assign `context.X =` directly 71 times, 29 of them `used_by`), so
which state a rule depends on cannot be seen from its signature; the header is included by
every rule file. Smallest fix, without redesign: move self-contained groups with their arrays
and functions into owners that hold `Context &`, as `Specializations` and `ClassLayout` already
do: (1) symbol numbering (`unit_numbers`, `local_unit_numbers`, `local_types`, `local_statics`,
`unit_number*`, `local_number*`, `:1220-1263`, `:1977-1982`) is lowering's and belongs in
`lower/`; (2) guides (`:634-679`); (3) VLA bounds (`:455-480`); (4) immediate invocations
(`:1786-1815`); (5) refused names (`:1481-1510`, `:1850-1858`).

### [high] [CONFIRMED] `Lowering` is one class across 25 files with per-unit and per-function state mixed
`lower/lowering.h:100-1601`. About 75 state members: per-unit (`symbols`, `class_symbols`,
`dynamic_initializers`, `thunks`, `runtime_symbols`) next to per-function (`live`,
`jump_targets`, `case_labels`, `unwind_nodes`, `element_positions`, `pending_tail`, `common`,
`assignment`, `this_value`). Five more classes are friends to reach it (`:192-197`). Harm: see
OWNERSHIP (hand reset); also every `lower/*.cpp` recompiles on any change to the header, and a
reader cannot tell which state a builtin's lowering may touch. Smallest fix: a `FunctionState`
struct holding the per-function members, value-initialized in `begin_function`; the class splits
later along the existing files.

### [medium] [CONFIRMED] Linkage is decided in `lower/`, by a recursive walk on every question
`lower/linkage.cpp:20-195`. `has_local_symbol` answers [basic.link] (internal linkage, unnamed
namespaces, types without linkage through template arguments, closures, block statics) by
walking the entity's types, specialization arguments and owners each time it is asked, with a
fresh `OwnedArray` (`LocalNames::classes`) per call and a linear duplicate test in it (`:153`).
It is asked from 17 places (`lower/lowering.cpp:112, 2080, 2096, 2160`, `mangling.cpp:533, 534,
2006`, `static-storage.cpp:80, 164, 179, 343, 650`, `folded-conditions.cpp:32`,
`type-information.cpp:182`), several times for one entity. The analysis already records parts
of it (`DeclarationRecord::internal`, `without_linkage`, `Context::linkage_computed`,
`rules/basic/linkage.cpp`). Harm: a language decision with two owners (STYLE-sema "Give each
decision an owner"), a heap allocation per question, and repeated work. Not in the table of
`doc/PLAN-sema2-migration.md` "Decisions repeated outside the rules". Smallest fix: compute once
per declaration, on first ask, into two bits of `DeclarationRecord` (known, local).

### [medium] [CONFIRMED] `VariableRecord` is the record of five declaration kinds, with fields reused under other meanings
`storage/storage.h:111-122` (`variable_record()` accepts Variable, DataMember, TypeAlias,
StaticAssert, BaseUsing), `context/context.cpp:2057` (alias), `:2075` (static_assert: `type` is
the condition's type, `initializer` the condition, `value` the syntax node number), `:2126`
(base using: `type` the qualifier, `value` three flag bits packed by hand), plus `value` as a
constant's value or a data member's byte offset (`storage.h:1293-1299`). Harm: the typed
boundary stops at the record: nothing prevents reading `value` of a base-using as an offset; a
type alias pays about 80 bytes for 8 used (see MEMORY). Smallest fix: `TypeAlias` gets a table
of `StoredType` (plus the optional attribute index); StaticAssert and BaseUsing get a small
record each; `DeclarationDetail` already dispatches by kind.

### [medium] [CONFIRMED] `CompoundTypeRecord::bound` is an untyped word that is one of five index types
`storage/type-interner.h:70-110`: `link_to`/`linked`, `bound_expression`/`expression_of_bound`,
`bound_template`/`template_of_bound`, `bound_specialization`/`specialization_of_bound` turn a
`CompoundTypeIndex`, `ExpressionIndex`, `DeclarationIndex` or `SpecializationIndex` into the
same `uint32_t bound`, which is also an array's N. Which it is depends on `kind`, checked by no
one. This is the one place the typed-index rule (`model/index.h`) is given up inside storage.
Smallest fix: a union of the five with accessors that check `kind`, as `ExpressionRecord::of`.

### [medium] [CONFIRMED] A fact carried to the code generator as a fabricated C type
`lower/back-end.cpp:127-143`: every sema2 function symbol is given the C type `void f()`
(`untold_function_type`), and `returns_int32` retypes it to `int f()`, because "from a function's
C type the CPUs' lowerings read one thing, whether its result is a 32-bit integer". Objects get
fabricated array-of-const-unsigned types the same way (`:164-169`). `lower/back-end.h:19`
includes `frontend/c/cc.h` into every lowering file, though the README says back-end.cpp is "the
only file that names the C front end's symbol table". KNOWN in direction (`doc/PLAN-sema2.md`
"Lowering": "When the back end has a symbol table of its own, that file alone changes"). The
smallest step before that: a flag on the symbol (`AstSymbolFlagReturnsInt32`) instead of a type.

### [medium] [CONFIRMED] `syntax/syntax.h`: 3,717 lines of hand-written tree readers in a header
About 200 inline functions and templates (`iteration_parts` `:214`, `assembly_words` `:592`,
`structured_binding_parts` `:1183`, `list_clauses` `:1695`, `DeclaredTokens` `:1907`,
`base_specifier_parts` `:2898`, `enum_head_part` `:3431`) that find an alternative's parts by
walking children, because the generated views do not tell them apart. Included by 19 files.
Harm: the grammar knowledge is in two places (the generator's grammar and these readers), and
the readers read children by kind and order, the hazard the plan says does not come across
("positional child access", `doc/PLAN-sema2.md` "The rule"). KNOWN in intent: the file's own
header says "each moves into the views as they grow". Smallest fix: no new reader is added here;
each is replaced when `gen-syntax-views.py` gains the alternative.

### [medium] [CONFIRMED] Unit-local symbol numbers depend on the order the lowering happens to ask
`context/context.cpp:1903-1911` (`unit_number` appends on first ask, in a `const` function
through `mutable` arrays, `context.h:1977`), `lower/lowering.cpp:473` (`(void)unit_local_number(...)`
called only for its side effect, to fix the order before a function is lowered). The `$_N` of a
closure or unnamed type is "the order they are asked for". Harm: any change in lowering order
(lazy emission, parallel lowering, a cache that skips a mangling) renames symbols; the state
lives in the analysis context though only the lowering writes it. Smallest fix: number at
declaration in the analysis (a counter per function on `FunctionRecord`, one per unit), which
also removes the PERF finding below.

### [low] [CONFIRMED] Statistics cover a third of the tables
`context/statistics.cpp:96-135` prints 22 tables. Missing: `specializations`,
`template_arguments`, `specialization_keys`, `closures`, `captures`, `bases`, `friends`,
`symbol_attributes`, `exception_specifications`, `type_traits`, the six `IndexMap`s,
`wide_constants`, none of `Context`'s 55 arrays, none of `ConstantMemory`'s arenas. For
template-heavy code these are a large share, so `-fcxx-sema2-statistics` and
`vtest sema2-model` cannot see growth there. Smallest fix: add the lines; a `for_each_table`
on `Storage` would keep the list from drifting.

### [low] [CONFIRMED] Doc drift
`doc/PLAN-sema2.md` "Types" says `CompoundTypeRecord` is 12 bytes; `storage/invariants.cpp:88`
asserts 16. "Records of several kinds" says `ExpressionRecord` is 28 bytes with a 12-byte
largest payload; `invariants.cpp:80` allows 36. "Scoped state" says "A rule never assigns the
state and restores it by hand"; see OWNERSHIP. `AGENTS.md` does not mention `sema2/` at all and
still describes `frontend/cplusplus/lower/` and `bench/*.py` harnesses that `vtest` replaced.

### [low] [CONFIRMED] Helper lambdas against the house rule
61 lambda helpers in the directories reviewed (`lower/extended-floating.cpp` 11,
`lower/builtins.cpp` 7, `lower/lowering.cpp` 6; `context/context.cpp:887` `declared_as`, `:2207`
`add`, `:2620` `member`). They are not `visit` cases. No allocating container, no `?:` found.
The three `.inc` includes are other modules' tables (`context/source.cpp:94`,
`context/diagnostics.cpp:185`, `lower/mangling.cpp:2052`); sema2 has none of its own.

## OWNERSHIP

### [high] [CONFIRMED mechanism, SUSPECTED extent] A job failure `longjmp`s past every owner: the whole model leaks in a long-lived process
`src/common/fail.cpp:36, 74` (`job_fail` and `vbug` `longjmp` to `job_jb`);
`src/include/frontend/cplusplus/owned.h:44-66, 562-566` (all front-end memory is `malloc`, freed
by `OwnedArray`'s destructor). `Analysis::State` (`sema2.cpp:21`) owns the `Context`, its
`Storage` (about 45 tables), 55 context arrays, `ConstantMemory`'s arenas, and during lowering
`Lowering`'s arrays and `BackEnd`'s. sema2 raises `VBUG` freely: every subscript
(`check_element`), every `Optional` read, `DeclarationDetail::expect`, `written_parameter`
(`context/context.cpp:669`). Any of them, or "out of memory", or the stack guard, skips all
destructors. Harm: in `vccd`, `vpp --batch` or an in-process `vbuild` compile, each internal
error on a large TU leaks its whole model (hundreds of MB for a V8-sized TU). What would settle
the extent: whether the driver runs C++ jobs in a forked child (then nothing leaks) or on a
thread of the server. Smallest fix that keeps `longjmp`: the job registers its `Analysis` (one
pointer) with the job's cleanup, run after the jump; or front-end arrays allocate from the job
region (`port/job-regions.h`) that the server already resets. Not found in `TODO.md`,
`doc/PLAN-robustness.md` or `doc/PLAN-sema2*.md` (TODO.md:621 records the same shape for the
preprocessor only).

### [medium] [CONFIRMED] Per-function lowering state is reset by hand in two places and pushed/popped by hand
`lower/lowering.cpp:340-360` (`begin_function` resets 14 members), `lower/exceptions.cpp:36-59`
(`begin_unwinding` resets 19 more). Not reset by either: `jump_targets`, `case_labels`,
`case_base`, `case_next`, `element_positions`, `common`, `assignment`, `pending_tail`,
`switch_mark`. They are kept balanced by paired statements instead
(`lower/statements.cpp:319-325, 512-519`, `lower/initialization.cpp:451-454, 464-467, 520-522`,
`lower/musttail.cpp:58-62`, `lower/exceptions.cpp:265-302`), while the same file uses `Restore`
for others (`lower/lowering.cpp:2694`, `lower/statements.cpp` `switch_mark`). Today each pair is
balanced on the paths I read, because failure is a sticky `failed` flag and not an early return
between push and pop. Harm: one `if (failed) return;` added between a push and its pop leaves a
stale jump target or element position for every later function of the unit, silently. Smallest
fix: the `FunctionState` struct above, reassigned whole in `begin_function`; pushes become a
small guard class as `BlockScope` is.

### [medium] [CONFIRMED] `Context` saves and restores its own state by hand
`context/context.cpp:1014-1021` (`declare_hidden_class`: `current`), `:1421-1428`
(`declare_template`: `current`), `:2601-2642` (`declare_va_list_class`: `current` and
`c_language`, 40 lines apart). `Restore` exists for exactly this (`context/restore.h`) and
`template_parameter_scope` (`:1463`) uses it. No early return sits between them today. In
`rules/`, `Context::Nesting inner = context.nesting;` copies (`rules/statement/
iteration-statement.cpp:118, 463`, `rules/template/statement-substitution.cpp:347`) and the 29
direct assignments of `context.used_by` are the same pattern.

### [medium] [CONFIRMED] Results passed through the context as counters compared before and after
`context/context.h:183` (`operators_chosen`), `:189` (`binary_count`: "a full-expression
applied none when the count did not change"), `:1435` (`aligned_names`), `:656` (`alias_named`,
"the last simple-template-id named"), `:1583` (`alias_folded`), `:1678` (`pack_named`),
`:430-436` (`jumps_reported`, `return_refused`, `ill_formed_cases`). Callers read the value,
analyse something, and read it again (`rules/template/template-arguments.cpp:1059`,
`rules/declaration/decl-specifier.cpp:389`, `rules/template/template-declaration.cpp:242`).
Harm: anything analysed in between that is not part of the construct (an instantiation
triggered by a use, a default argument, a constraint check) moves the counter too, so the
caller draws a conclusion about its own syntax from another entity's. `DefinitionApart`
(`context.h:2091`) resets `within` for that reason but none of these. Smallest fix: the
analysing function returns the fact in its result (`Analysed<T>` with a flag), counters go.

### [medium] [CONFIRMED] The lowering writes into the analysis model
`context/context.cpp:25` (`mark_lowering_nonconstant`, a bit in `ExpressionRecord` set by
lowering's fold), `:1295-1329` (`remember_constant`, `begin_constant`, `end_constant`: "for the
evaluator and lowering alike"), `unit_numbers` above, `ConstantMemory` (`context.constants`,
shared by the three `Evaluator`s of `lower/lowering.h:978-980` and the analysis's).
`ExpressionRecord` is also changed after creation by `parenthesized`, `braced`,
`mark_operator_syntax`, `mark_subscript`, `mark_array_element` (`context.h:1146-1158`) and
overwritten whole by `name_captured` (`context/closures.cpp:346`:
`expressions[e] = expressions[as]`), though `storage.h:316` says "a payload is written when the
record is made". Harm: the model is not read-only once analysis ends, which blocks lowering
functions in parallel and makes `-fcxx-dump` output depend on whether lowering ran. Smallest
fix: `lowering_nonconstant` and the constant cache move to side tables owned by `Lowering`.

### [medium] [SUSPECTED] `ConstantView` and `Table::run` hand out raw pointers into arrays that grow
`context/evaluation/memory.h:24-32` (`ConstantView`: three raw pointers into the `stack`/`heap`
arenas, "valid until the next object is made"), `:136` (`Object &operator[]`), `:187`
(`Allocation &allocation`); `storage/table.h:69-80` (`Table::run` returns a pointer subrange,
"for a walk that appends nothing to this table"), used at `storage/model.cpp:1581-1600` and
`context/context.cpp:1653` (both append nothing in the loop: fine). The evaluator knows the
hazard (`context/evaluation/allocation.cpp:402`: "a destructor's calls may have moved the
objects", then re-finds). The ASan build's exact growth catches a stale reference only while an
array is under 1,024 elements (`owned.h:259`); the arenas and the main tables pass that at once.
What would settle it: an audit of every `memory.view(` in `context/evaluation/` for a call that
can push between the view and its last use. `OwnedArray::run` (index-based `TableRun`,
`owned.h:440`) exists and is the safe form; `Table::run` should return it.

### [low] [CONFIRMED] Two stored copies of every named template parameter
`context/context.cpp:1416-1418` appends a template's parameters as its run; `:1473-1475`
appends each named one again as its own declaration's record. `redeclare_template` (`:1652-1659`)
merges later default arguments into the run only. Harm: the declaration's copy keeps stale
defaults; 64 bytes each. What reads defaults through the declaration's copy I did not trace
(SUSPECTED as a bug, CONFIRMED as duplication). Smallest fix: the declaration's detail points at
the run's element.

### [low] [CONFIRMED] Dead records left behind when a run is rebuilt
`context/context.cpp:689-696` (`add_parameter` copies a list to the table's end when another
list was made after it), `:2177-2186` (`add_base` likewise), `:1719-1728`
(`replace_template_parameters`). The old runs stay. Small, but unbounded with nested
instantiation while a declarator is read.

### [low] [CONFIRMED] `heap_calls` is one process-wide counter
`src/include/frontend/cplusplus/owned.h:43`. `Measurement` reads it as "the heap calls of the
interval"; with two TUs analysed on threads of one process the number is the sum of both. Only
`-fcxx-sema2-statistics` and `vtest sema2-model` read it.

### [low] [SUSPECTED] Staged nodes: an 8-slot ring nothing guards
`context/context.h:1860`, `context/context.cpp:74-79`. `new (context) Node(...)` takes the next
of 8 slots; correctness rests on "a node is never kept" (`context/staged-node.h:5`). No held
node pointer exists today (grep: 0). A node constructor that itself makes 8 nodes before it
returns, or one held pointer, overwrites a live node without a diagnostic. A debug-build
generation counter in the 16-byte header would catch it.

## PERF

### [high] [CONFIRMED] `$_N` numbering of closures is quadratic per name, cubic per unit
`context/context.cpp:1903-1922`. `unit_number` is a linear search of `unit_numbers`.
`unit_number_in_function` loops `for (i = 0; i < unit_number(unnamed); i++)`, calling the linear
search in its condition on every iteration, and reads `scope().function()` (a walk up the
scopes) per element. It is reached from `Mangler::closure_type_name` (`lower/mangling.cpp:419`)
for every closure that is not "numbered", which is every lambda in an ordinary (not inline, not
template, not constexpr) function (`context/closures.cpp:19-31`), and from `unnamed_type_name`
(`lower/mangling.cpp:2011`). n is the number of such lambdas and unnamed types in the unit; a
name is mangled at least once per closure member (operator(), `__invoke`, the conversion) and
again wherever the closure type is a template argument. Cost is about n² per mangling, n³ per
unit: n = 1,000 (a test file with lambdas in `TEST` bodies) is on the order of 10⁹ steps.
`local_unit_number` (`:2020`), `local_number` (`:2036`) and `local_static_number` (`:1209`) are
linear per name the same way, each calling `same_symbol_name`, which walks scope members.
Smallest fix: keep the number on the record at first ask (a `uint32_t` on `ClosureRecord`, an
`IndexMap<DeclarationIndex → number>` for the rest) and a per-function counter.

### [high] [CONFIRMED] `Lowering::symbols_of` is a linear search over every class with a symbol
`lower/virtual-tables.cpp:27-34`. `class_symbols` gets an entry for each class whose virtual
table, VTT, type_info, complete or deleting destructor symbol was asked (`:187, 215, 315, 539,
567`). Each ask scans the array, twice (once to test, once to store). n is the number of such
classes in the unit (thousands in a large TU); asks are per constructor, per destructor call,
per `typeid`/catch/throw. Smallest fix: a dense `Table<DeclarationIndex, uint32_t>` slot index
beside `symbols` (`lower/lowering.h:988`), or the five symbols in a `Table` keyed by
`ClassRecordIndex`.

### [medium] [CONFIRMED mechanism, SUSPECTED size] Hidden declarations are found by walking a scope's whole hidden list
Every class template specialization (`rules/template/instantiation.cpp:1656`), function template
specialization (`:1895, :2941`, `argument-deduction.cpp:1943`), variable template specialization,
deduction guide, partial specialization, closure type (`context/closures.cpp:37-47`) and builtin
is put on its scope's `hidden` list by `Context::hide` (`context/context.cpp:482-493`), newest
first, all names together. `hidden_friend`, `hidden_template`, `hidden_variable` (`:951-1002`)
test `hidden_names.first(scope, name)` and then walk the whole list comparing names; `reveal`
(`:1026-1043`) walks it to unlink. For `namespace std` in a libc++ TU the list holds every
specialization of every std template (H in the tens of thousands), and a friend function such as
`operator==` shares its name with hidden specializations, so the guard passes. The walk runs per
friend declaration, and a class template's friends are declared again for each instantiation.
What would settle the size: the length of std's hidden list and the count of `hidden_friend`
calls on a libc++ TU. Smallest fix: chain hidden declarations of one name through `same_name`
(unused for hidden records) from the `hidden_names` slot, and walk that.

### [medium] [CONFIRMED] Virtual table and VTT layouts are rebuilt on every question
`VtableLayout` and `VttLayout` are built from the class hierarchy each time
(`lower/vtable-layout.h:11`: "Every offset is computed from the classes' layouts when it is
asked for"). Call sites: `lower/lowering.cpp:639` (for each virtual function definition the
whole table is laid out to find that function's thunks: quadratic in a class's virtual
functions), `:1334` (`VttLayout(c)` per base with virtual bases, per constructor and destructor),
`lower/constants.cpp:30` (per constant object's vptr when the class has virtual bases),
`lower/virtual-tables.cpp:195` (the whole layout to take `.components.size()`), `:243` (one per
VTT entry inside a loop). Each construction allocates several `OwnedArray`s and recomputes final
overriders (`context/overriders.h`). n is virtual functions per class times classes. Smallest
fix: cache the complete-object `VtableLayout` and the `VttLayout` per class in `ClassSymbols`.

### [medium] [CONFIRMED] ABI classification of a class is recomputed, with a heap allocation, per argument of every call
`lower/objects.cpp:176-228` (`passed_as`): for a class above the by-size cases it makes an
`OwnedArray<Field>` and flattens the class recursively (`fields_of`, `:30`), on every call
argument, parameter and result. The answer depends on (type, result, vector register width)
only. Against the stated goal of no temporary per call (`doc/PLAN-sema2.md` "Measurements").
Smallest fix: cache the `Passed` pair per class (same per-class table as above); use a
`ScratchFrame` for the fields.

### [medium] [CONFIRMED] Name chains are appended by walking to their tail
`context/context.cpp:578-581` (`chain_name`): a new declaration of a name already in the scope
walks `same_name` to the end. k overloads of one name in one scope cost k²/2 steps
(`operator<<`, `operator==`, `get`, `swap` in a namespace: hundreds each with libc++;
`declare_namespace` `:2666-2670` does the same for inline namespaces). Smallest fix: the
`NameIndex` slot (12 bytes: scope, name, first) gains `last`.

### [medium] [CONFIRMED] Constant evaluation scans all destroyed-subobject records on every store
`context/evaluation/memory.h:96-103` (`part_ended`, linear), called on every store
(`context/evaluation/object.cpp:1219`) and at `allocation.cpp:495`. `end_part` (`:81`) appends
one record per destroyed subobject (`std::destroy_at` in constant evaluation: each element of a
constexpr `std::vector` or `std::string`), and records are dropped only by `begin_part` on the
same bytes or when the outermost evaluation restarts (`memory.cpp:86-92`); `truncate` and
`release` do not prune them. n is destroy_at calls in one outermost evaluation; stores become
O(n). Smallest fix: prune in `truncate`/`release` by serial, and skip the scan when the array
is empty for that object (a flag on `Object`).

### [low] [CONFIRMED] Linear side arrays on `Context` consulted by key
`written_bounds` and `parameter_bounds` (`context/context.cpp:1173-1187`, asked per local
variable and per function definition by `lower/lowering.cpp:1082, 653`: O(variables × VLAs),
zero when the unit has no VLA), `written_parameter` (`:664`), `written_by_alias` (`:672`, asked
per dependent type mangled, `lower/mangling.cpp:2276`), `weakest_alignment` (`:1929`, asked per
pointer access by `lower/lowering.cpp:3284`, n = realigned typedefs), `carries_alignment`
(`:1950`), `friend_template` (`:1706`), `alias_guide` (`context.h:669`), `refused` (`:2869`),
`is_ill_formed_template` (`:2842`), `declared_unbounded` (`:599`), `closure_in` and
`last_closure_in` (`context/closures.cpp:169, 240`: every closure of the unit per call),
`BackEnd::constant_words` (`lower/back-end.cpp:161`, 68-byte records, per vector constant),
`TypeInterner::depends` (`storage/type-interner.h:147`, per interned type whose element is an
enumeration, n = dependent enumerations). Each is small until a unit has many of the thing;
`IndexMap` is there for all of them.

### [low] [SUSPECTED] `bit_field_unit` may redo a class's division on every access
`lower/lowering.cpp:3836-3846`: the units are recomputed when `bit_field_units[at].access.bytes`
is 0, and `lower/bit-field-units.h:14` says a zero range means "the field's own are what is
accessed", a legitimate result. If so, such a field re-runs `divide_bit_fields` for its whole
class on each access. What would settle it: whether `BitFieldDivision::run` ever leaves
`access.bytes == 0` for a placed field. Fix: a separate "divided" bit.

## MEMORY

Record sizes, counted from the declarations (the asserted ones are `storage/invariants.cpp:80-88`;
the rest are my count of fields with 4-byte alignment and may be off by padding):

| record | bytes | per | notes |
|---|---|---|---|
| `ExpressionRecord` | ≤ 36 (asserted) | expression, instantiated ones too | 8 type, 4 kind/category/parens/flags, 4 where, ≤ 20 payload |
| `StatementRecord` | ≤ 24 (asserted) | statement | |
| `DeclarationRecord` | 32 | declaration of any kind | name, where, flags, detail (8), scope, next, same_name |
| `ScopeRecord` | 48 | every block, parameter scope, template-parameter scope, class, namespace | |
| `FunctionRecord` | ≈ 176, not asserted | function declaration | two `FunctionParameters` (≈ 32 each), 18 optional indexes, 33 flag bits |
| `ParameterRecord` | ≈ 36 | parameter of every declaration | |
| `VariableRecord` | ≈ 80 (8-aligned) | variable, parameter variable, data member, type alias, static_assert, base using | |
| `ClassRecord` | ≤ 160 (asserted) | class, each specialization | |
| `TemplateRecord` | ≤ 80 (asserted) | template | |
| `TemplateParameter` | ≈ 64 | template parameter, named ones twice | |
| `TemplateArgument` | 24 | argument of every specialization key | |
| `SpecializationRecord` | 32 | specialization, written template-id, pack, satisfaction answer | |
| `CompoundTypeRecord` | 16 (asserted) | distinct compound type | |
| `ClosureRecord` | ≈ 68 | lambda | |
| handles `Type`, `Declaration`, `Expression` | 16 | in scratch and context arrays only | storage pointer + index |

Growth and release: every table is an `OwnedArray` (`storage/table.h:148`): `malloc`, doubling
from 16, `realloc` (`owned.h:505-535`); no reservation beyond the doubling, so use is at worst
2x the records plus the old block during a move. Nothing is released before `Analysis` ends;
`Analysis` lives through lowering (`sema2.cpp:103-112`).

### [medium] [CONFIRMED] Nothing a failed or speculative analysis made is ever given back
The only truncation of a storage table is `parameters` (`context/context.cpp:779`). Expressions,
statements, scopes, declarations, template arguments and specialization records made during a
substitution that fails (SFINAE, a non-viable candidate, a deduction attempt, a probe such as
`rules/template/non-type-arguments.cpp:395` "probe") stay in the tables to the end of the unit,
and through lowering. Compound types are interned, so they cost once; expressions are not. How
much this is on a real TU is not measured anywhere I found (`doc/PLAN-sema2.md` "Tokens, and
what a cache of substitutions would give" is the nearest). What would settle it: count
expression records reachable from a declaration against records made, on one libc++ TU.
Smallest fix where it is cheap: a mark/truncate of `expressions`, `expression_lists` and
`statements` around a substitution whose result is discarded and which declared nothing
(`Table::truncate` exists).

### [medium] [CONFIRMED] A type alias costs about 112 bytes, of which 8 are its type
`context/context.cpp:2057-2065`: `declare_type_alias` appends a whole `VariableRecord` (≈ 80
bytes: initializer, constant state, bit-field, instantiation, specialization, value, placeholder,
binding, defined_at) to hold a `StoredType` and at most a symbol-attributes index, plus the
32-byte declaration. Member typedefs are declared again for each class template specialization;
libc++ containers have dozens each. Same for `StaticAssert` and `BaseUsing` records. Smallest
fix: see ARCHITECTURE (a table of their own, 8 to 12 bytes).

### [low] [CONFIRMED] `FunctionRecord` has no size check and stores its parameter header twice
`storage/storage.h:1157-1280`. `parameters` and `definition_parameters` are two full
`FunctionParameters` (first, count, 4 flags, exception, conditions, diagnoses, scope, cv, ref,
convention); `set_conditions`/`set_diagnoses` (`context/context.cpp:2317-2329`) write both, and
only `first` and `scope` can differ. Expression, Statement, Template and Class records have a
`static_assert` on size; the record with the most instances per class instantiation does not.
Smallest fix: `definition_parameters` shrinks to its `first` and `scope`; add the assert.

### [low] [CONFIRMED] `ScopeRecord` is 48 bytes for every block
`storage/storage.h:790-825`. `hidden`, `hidden_types`, `directives`, `inline_namespaces` (16
bytes) are only ever set on namespace and class scopes; `function` only on parameter scopes;
a block scope is made for every compound statement of every instantiated body
(`context/context.cpp:339`). Smallest fix: the namespace/class-only fields move to
`NamespaceRecord`/`ClassRecord`.

### [low] [CONFIRMED] Dense per-declaration side tables in the lowering
`lower/lowering.h:988-991`: `symbols` (4 bytes), `locals` (an `Optional<gen::Value>`) and
`bit_field_units` (32 bytes) are each as long as the unit's declaration table
(`lower/lowering.cpp:156, 349`, `lower/bit-field-units.cpp:246`). They come from `calloc`, so
untouched pages are not resident; `locals` is cleared per function through `placed_locals`,
which is right. Noted for the size: 32 bytes × declarations of address space for bit-field
units, where an `IndexMap` keyed by the bit-fields would be proportional to bit-fields.

### [low] [CONFIRMED] Constant evaluation keeps a mask byte per value byte and never shrinks
`context/evaluation/memory.h:303-315`: an object's footprint is 2 × its bytes plus 2 bytes per
union. `places` (4 bytes per object ever made in an outermost evaluation, `memory.cpp:16`) and
`kept_bytes` (every constant variable's value, twice its size, for the unit's lifetime) only
grow. Fine at today's sizes; a constexpr table of some MB is held three times (value, mask,
kept copy).

## BUGS

### [low] [SUSPECTED] A compound type's cached `dependent` bit is not updated when its enumeration becomes dependent later
`storage/type-interner.h:115-118, 147-150`: `depends()` consults `dependent_enumerations` when a
record is interned and stores the answer in the record. `pattern_enumerator`
(`context/context.cpp:1808-1814`) calls `depend_on` only when it meets the first
value-dependent enumerator, after the enumeration's type may already have been used to intern
`E *`, `E[]` or a function type (an earlier enumerator's initializer naming `E`, or a
declaration between an opaque declaration and the definition). Those records keep
`dependent = false`. What would settle it: whether any path interns a type over an enumeration
of a template before its enumerator-list is complete.

### [low] [SUSPECTED] Stale default arguments in a template parameter's own declaration record
See OWNERSHIP, "Two stored copies of every named template parameter".

# PLAN-sema2: the C++ semantic rules rewritten, behind -fsema2

Status: S2-2 done: namespace-scope `int` variables and `int()` functions
analysed by sema2 alone, compiled and run (`-c`, `-o`) through sema2's
own lowering, then templates, classes and `std::cout` (Steps).  What is
left is ported from the old analysis a subsystem at a time:
`PLAN-sema2-migration.md`, which has the order, the packages and the
measurements.

## Why

`SemanticAnalysis` owns practically everything: 145k lines of analysis,
13.5k in `sema.h`, 31 files outside sema that name it.  We know what we
want instead; this plan writes it from nothing, one rule at a time.

## The rule: no dependency on the old analysis

sema2 (`src/frontend/cplusplus/sema2/`) includes nothing of `sema/` or
`sema.h` and calls none of it: not its storage, its tables, its result
codes or its helpers.  What it shares with the rest of the front end is
what comes before analysis: the parser's syntax tree read through the
grammar views (`syntax.h`, `syntax-views.inc`) and the token stream.  The
hazards of the old code (output parameters, `VTRY`, sentinel indexes,
positional child access, manual state restoration, raw table indexing) do
not come across.

The old analysis's rules do come across (since 2026-12-21): its rule
code, the logic real programs and clang's tests have proven (an ABI
rule's corner, clang's behaviour where the standard leaves room, a case
that once miscompiled), may be copied into sema2 when it is rewritten
onto sema2's existing APIs (`Context`, `Type`, `LookupResult`, the views
and the rest) and follows STYLE-sema.md, with its tests.  Porting is
preferred to deriving a rule anew.  Calling the old code, including its
headers or holding its types is not allowed.

With `-fsema2` the driver (`driver/compile.cpp`) runs sema2 in place of the
old analysis, right after the parse.  There is no fallback: what sema2 has
no rule for yet is an error naming its subclause ("-fsema2 does not analyse
X yet [label]").  Without the flag nothing changes.

## Scope: C++20, measured on clang's tests

sema2 follows C++20 (n4861).  `-fsema2` takes `-std=c++20` and later; an
older edition is an error.  What a later edition adds is a rule asked for by
its row of `diff/language-features.inc` (`context.has(LanguageFeature::X)`),
so C++20 refuses it as clang does; today: `auto(x)`, explicit object
parameters and `operator[]` of any number of arguments (C++23), what libc++
and libc++abi need in V8's C++26 build.  Not yet: an explicit object
parameter of a lambda with captures or of a conversion function, and
[basic.scope.scope]'s rule that `f(int)` and `f(this A &, int)` are one
function declared twice.

sema2's measure is `vtest sema2`: the 978 C++20 runs (last `-std=` is c++20, gnu++20 or c++2a, as `cxx-sema --by-std` counts them) of cxx-sema's
tests (clang/test/CXX, SemaCXX, SemaTemplate, src/test/cxx/sema), judged
against clang's recorded error lines (`src/test/cxx/sema/clang-oracle.tsv`,
no clang runs): agree, not yet (a refusal), not parsed (the parser's or
preprocessor's errors stop sema2), wrong and crash (always failures).
`src/test/cxx/sema2/clang-cxx20.tsv` is the ratchet: an agreeing run must go
on agreeing, a new one is blessed in the commit that made it.  The summary
tallies refusals by subclause in the tests' own files: what to write next.

Baseline (S2-1): 3 agree, 877 not yet, 98 not parsed, 0 wrong; 12035
refusals: [dcl.pre] 5766 (simple-declarations), [namespace.def] 2026,
[temp.pre] 1301, [basic.fundamental] 1125, [dcl.fct] 681, ...

## Layers

| Layer | Responsibility | Where |
|---|---|---|
| Syntax | typed grammar productions | `syntax-views.inc` (exists) |
| Rules | the standard as executable pseudocode | `sema2/rules/CLAUSE/` |
| Model | types, declarations, scopes, expressions, statements | `sema2/model/` |
| Context | what a rule may ask: diagnostics, scopes, instantiation, evaluation | `sema2/context/` |
| Storage | tables, indexes, interning | `sema2/storage/` |

A rule knows nothing of storage: someone reading the standard can review it
without knowing the representation.  Rules cite `[label]/paragraph` of
n4861 (`work/spec/cxx-spec/`) and follow its words; an extension is
`[ext:NAME]`, never mixed into a standard rule.

sema2's directories are layers, each including only those below it;
`vtest --check cxx-layering` (CI) fails on an include across them, a
relative one or one from the include root:

| Directory | Includes none of | Because |
| --- | --- | --- |
| `syntax/` | `model/`, `storage/`, `context/`, `rules/`, `lower/` | the grammar views know no model |
| `model/` | `storage/`, `context/`, `rules/`, `lower/` | a handle's header names no record |
| `storage/` | `context/`, `rules/`, `lower/` | storage is below what builds in it |
| `context/` | `rules/`, `lower/` | a rule asks the context, not the reverse |
| `rules/` | `storage/`, `lower/` | a rule sees the context and the model, never storage |
| `lower/` | `rules/`, `syntax/` | lowering reads the model |

`sema2.cpp`, at the top, is the entry point and the only file that names
both `rules/` and `lower/`.  The check reads direct includes only: a
rule includes `context.h`, which includes `storage.h`, so a rule can
still name a record.  That a rule never does is a rule of review, not of
the check.  The model's handles are defined in
`storage/model.cpp`, which may read the records.

## How it grows (very slowly)

(So it did until 2026-12-22; `PLAN-sema2-migration.md` "How a package is
done" is the way since.)

- One piece at a time: the smallest program that needs one more rule.  The
  piece adds exactly the model, context and storage that rule needs, named
  as the standard names it, and nothing ahead of its consumer.
- Each piece comes with tests: inputs sema2 accepts, and the refusal of
  what it does not take yet.
- Error handling: a rule's result says why it has no value ("Results of
  analysis"); substitution failure, speculation and recovery are designed
  by the first rule that needs them.
- Code generation: sema2 has none yet (`-fsyntax-only` only).  It gets its
  own path to VIR (the `vir-build/` library, not the old lowering's input)
  when a whole program can be analysed.

## How the code reads

See the [sema style guide](STYLE-sema.md) for examples and review checks.

- A loop over one array is a range-for (`for (const TemplateParameter
  &parameter : parameters)`); one that compares each element with the
  earlier ones walks the same range and stops at itself.  An index stays
  only where two arrays are walked in step.
- A syntax element of several possible kinds is dispatched by its view's
  `visit` with one lambda per kind (`Overloaded{...}`), a catch-all on the
  base view refusing the rest, never by a chain of `is(SyntaxKind::X)`
  tests and casts.  (Lambdas here are the visit's cases, not helpers to
  save lines: plain loops stay plain.)
- A record is reached by the typed index of its table, never by an
  integer (`model/index.h`: `DeclarationIndex`, `ScopeIndex`,
  `ExpressionIndex`, ...; `storage/table.h`: `Table<Index, Record>`, whose
  subscript takes its own index alone, and `List`/`Run` for a record's run
  of elements).  Only a table makes an index (`append`, `next`): the
  position behind one is private to `Table` and `DeclarationDetail`, so
  no rule makes an index from an integer or reads one back.  `after`, the
  one arithmetic, exists only for the tables made in runs (list elements,
  parameters, template parameters: `made_in_runs`); indexes have no order
  (the model says what came first, as `Scope::members_after` does), and
  compare only with their own table's.  The last position is none's: a
  table that would reach it fails a check, as an overflowing `after`
  does.  A handle carries its record's (`Handle<I>`) and compares only
  within its family (a `Declaration` with a `Function`, never with a
  `Scope`); an iterator compares its owner as well as its place.  An
  `Optional` of an index is four bytes.  A range of the model (a
  function's parameters, a call's arguments, a compound statement's
  statements, a declaration statement's variables) has `begin`, `end`,
  `size` and `empty`, the last two without a walk; it reads storage by
  index as it goes, so it stays valid while tables grow.  A scope's
  members are a list: no `size`.  `storage/invariants.cpp` checks
  all of this when sema2 compiles, each operation as a concept that must or
  must not compile; `sema2-model-test` (ctest) runs what only a failing
  program reaches: `after` past the last position, from an empty table's
  first index (no records allocated), and `Scope::members_after` given
  another scope's member, which fails a check rather than walk the wrong
  list.
  A declaration's kind and its own record, in the table its kind says,
  are one `DeclarationDetail`, made only by a named constructor
  (`DeclarationDetail::function(record)`, `::variable`, `::data_member`,
  `::type_alias`, ...): no kind comes without its record, and the kind is
  stored once.  A read names the record it wants (`function_record()`)
  and fails a check when the kind has another.  Numbers
  left are counts and offsets within a run.

## Types

A rule holds a `Type` (`model/type.h`): what it asks ([basic.types],
`is_int`, `as_class`, `==`) needs the storage a class's declaration is in,
so a `Type` carries it (16 bytes; none for a fundamental type).  A record
holds a `StoredType` (8 bytes, no pointer): its form (`TypeForm`), the
fundamental type, and in one union a class's declaration index or a
compound type's record index; storage binds it again (`Type::bound`) when
a rule asks for the type, and a record stores `type.stored()`.

Compound types ([basic.compound]) are interned (T1,
`storage/type-interner.h`): one `CompoundTypeRecord` (its kind and the
`StoredType` it is made from, 12 bytes) per structurally distinct type in
the translation unit, found through an open-addressing index of record
indexes (4 bytes a slot).  So two types are the same exactly when their
stored forms are, whatever their depth: `==` is one compare of 8 bytes and
the storage pointer.  A type's parts are of its own storage
(`Type::pointer_to` checks it): a class of another storage is another
declaration, though its index may be the same.  Fundamental and class
types make no record: most types a program names are one of the two, and
they cost no lookup.  The other choice, every type a four-byte index into
interned records (the old analysis' `TypeIndex`), makes `int` a lookup too
and moves nothing a rule asks into the 8 bytes.

A rule reads a compound type through its projection, made only from a
type of that kind: `Type::as_pointer()` is an `Optional<PointerType>`
whose `pointee()` binds the record's element.  Each kind gets its
projection with the first rule that reads it ([dcl.ref], [dcl.array],
[dcl.fct] next).

cv-qualifiers ([basic.type.qualifier], T2) are in the `StoredType`, in
what was padding, at the level they qualify: `const int *` interns a
pointer whose element is `const int`; `int *const` is the record of
`int *` with const on the outer `StoredType`.  So a qualified type costs
no record, `Type::unqualified()` and `qualified()` are copies, and the
interner hashes and compares the element's qualifiers with it.  Spelling
and a typedef's identity are not in the type: they stay with the
declaration that named it.  The categories of [basic.fundamental] and
[basic.types]/9 (`is_integral`, `is_floating_point`, `is_arithmetic`,
`is_scalar`) answer for every cv-qualification alike.

## Records of several kinds

An expression's and a statement's record is what every one has (type,
category, kind, place) and a payload: one small struct per kind, in a
union whose member is the one the kind names (`Storage::ExpressionRecord`
and `StatementRecord`).  The context writes the payload with the record;
the model's accessor of a kind reads it through `of(kind)`, which checks
the kind first, so an inactive member is never read.  Every payload is
trivially copyable and 4-aligned: records move with realloc, and an
integer literal's 64-bit value is two halves, so that no record is
8-aligned for it.  A new kind adds a payload no larger than the largest
(today a call's: function and argument run, 12 bytes) at no cost to the
others; one that needs more gets a table of its own, its payload an index
there.  Measured: `ExpressionRecord` 40 -> 28 bytes, `StatementRecord`
28 -> 16; table bytes 15-29% less in every workload, instructions within
2%.

## Lookup

`Context::unqualified_lookup(name)` ([basic.lookup.unqual]) answers a
`LookupResult` (`model/lookup.h`): the declarations of the name in the one
scope where lookup stopped ([basic.lookup]/1), a range in declaration
order, with `empty()` and `first()`.  It is answered by a name index
(`storage/name-index.h`): one hash table for the translation unit, keyed
by scope and name, giving the first declaration of the name there; the
others follow through `same_name` in their records.  A lookup is a probe
per enclosing scope, not a walk of each scope's members (vtest
sema2-model at N = 8000: declarations 57,584 -> 1,677 instructions per N,
references 115,998 -> 3,176).  A new declaration finds what it redeclares or
overloads with `Context::declarations_here(name)`: the same result for
the current scope alone, never an enclosing one, which it hides
(functions 209,263 -> 5,248 instructions per N at 8000).  A call walks it for its candidates;
a name that must denote one entity takes `first()`.  Redeclaration checks
ask one region (`Scope::find`, [basic.scope.declarative]).

## Results of analysis

A rule returns `Analysed<T>` (`context/analysed.h`): the value, or a
`Failure` that says why there is none, after its diagnostic:
`Diagnosed` (the program is ill-formed, `Context::ill_formed`) or
`Unsupported` (sema2 has no rule yet, `Context::not_yet`: a refusal,
never a guess).  Those two make a `Failed`, which converts to an
`Analysed` of any type; a caller that cannot go on passes it up,
`return value.failure();`, and the reason reaches the top unchanged
(asking a value for its failure is an internal error).  A rule that only
checks returns `Checked` (`Analysed<Done>`): `done`, or the failure.  An
`Analysed` is `[[nodiscard]]`: a result is passed up or, at a
recovery point (a declaration, a member declarator, a deferred member
body, a templated declaration: its failure reported, the next one
analysed), discarded with `(void)` and a comment.  An Optional` stays for what may be absent without an error (a lookup that
finds nothing, an omitted operand).  A declaration statement takes its
declaration's result in place of comparing the error count.  Not yet:
substitution failure ([temp.deduct]/8, no diagnostic), speculation and
recovery after an error; their rules decide whether they are a third
`Failure` or a context of their own.

A declaration in which a refusal was reported declares nothing, so its
names would be reported as undeclared at every use, an error clang does
not give and a count that buries the refusal that caused it.  At each
recovery point the context keeps the identifiers of such a declaration
(not of its function bodies, initializers or members, which are recovery
points of their own) with the scope it is in (`Context::names_refused`);
an unqualified, qualified or member lookup that finds nothing, of a name
so kept in a scope it searched (a class template specialization's: its
pattern's too), is refused with no diagnostic of its own.  The
identifiers are an over-approximation (the names a declaration uses
besides), harmless: a translation unit with a refusal is not judged.

## Context

A rule asks one `Context` (`context/context.h`), made of parts that each
own their data:
- `SourceReader` (`source.h`): the tokens; where syntax was written, the
  name an identifier is a use of, a literal's kind, type and value.  The
  only reader of tokens, and the only maker of a `Location` or a `Name`.
- `Diagnostics` (`diagnostics.h`): the error output and count;
  `ill_formed` and `not_yet`, each making the `Failed` a rule returns.
- `Context` itself: the storage and the model built in it (declarations,
  expressions, statements), and where analysis is: the current scope, the
  enclosing function's return type, unqualified lookup from there.
The parts are a chain of bases (`Context` is a `Diagnostics`, a
`Diagnostics` a `SourceReader`: a diagnostic is at a place in the
source), so a rule still writes `context.name(id)` and
`context.ill_formed(...)`; none is virtual.  Building the model and
tracking the position share the current scope and stay one class until
a rule needs them apart.

What follows from one decision has an owner (doc/STYLE-sema.md, "Give
each decision an owner"): the entity, whose handle's mutations take
`Context&` (`Function::mark_inline(context)`, defined in
`context/function.cpp`; `Class`, `DataMember` and `BaseClass` in
`context/class.cpp`), reading its record through `record()` and changing
it through `mutable_record(context)`, or an operation with state or an
algorithm of its own: `Specializations` (a specialization's key, state
and explicit policy, over storage's `SpecializationKeys`), `ClassLayout`
(one class's placement, empty subobjects included), `Substitution`.  `vtest --check cxx-layering` holds each of
their fields to the owner's file.

## Scoped state

What analysis sets for a while (the current scope, the enclosing
function's return type) is set through `Restore<T>` (`context/restore.h`):
it saves the value when made and puts it back when it ends, on every
path out, a failed rule's early return among them.  `EnteredScope`,
`FunctionScope` and `BlockScope` are made of `Restore`s and say only what
they set; `Context::template_parameter_scope` uses one directly.  A
rule never assigns the state and restores it by hand.

## Standard library facilities

Evaluated 2026-12-20 for sema2, against `vtest --check std-headers`'s
allowlist (doc/RESEARCH-std-freestanding.md) and the tree's dialect
(`-std=gnu++23 -fno-exceptions`).  Sizes measured with clang++ 23 and
libstdc++; "v++" means vcc's own front end parses the header
(`cplusplus-check`).

| Facility | Decision | Why |
| --- | --- | --- |
| `std::optional` (allowed) | Not for indexes or handles: `cplusplus::Optional` | `std::optional<DeclarationIndex>` is 8 bytes, `Optional` 4: index 0 is the empty state, and records hold many.  `std::optional` stays fine for a value with no spare state |
| `std::variant` (banned) | No: a kind and a union (`ExpressionRecord::Payload`) | `variant<3 payloads of 8 bytes>` is 12 bytes, as the union with its kind, but its access throws `bad_variant_access` and the kind is in the record already; `of(kind)` checks the read |
| `std::expected` (`<expected>`, not allowed) | Not yet, for `Analysed<T>`: see below | parses in v++ and leaves no undefined symbol under `-fno-exceptions` with `*`; `expected<T, Failure>` is what `Analysed<T>` is, and smaller for a handle |
| `std::span` (`<span>`, not allowed) | No: `CheckedSpan` (`owned.h`) | v++ parses it now; `CheckedSpan` checks each index in release builds, `span::operator[]` does not |
| `std::ranges`, `<ranges>` (banned) | No | the model's ranges are four begin/end/size types (`SizedRange` in invariants.cpp); views would add templates for the one filter lookup needed, now the name index's chain |
| `<concepts>`, `<type_traits>` (allowed) | Yes | invariants.cpp states the model's contracts as concepts |
| `std::bit_cast`, `bit_width` (`<bit>`, allowed) | Yes | statistics' growth count, test records |
| `<algorithm>` (allowed) | When a sort or search needs it | nothing in sema2 needs one yet |
| `std::to_underlying`, `std::unreachable` (C++23, `<utility>`) | Yes where an enum indexes or a switch is exhaustive | already in `enum-array.h` |

`Analysed<T>` against `std::expected<T, Failure>` (clang++ 23,
libstdc++, `-std=gnu++23 -fno-exceptions -fno-rtti`, x86-64), in bytes:

| T | `Analysed<T>` | `std::expected<T, Failure>` |
| --- | ---: | ---: |
| `DeclarationIndex` | 8 | 8 |
| `Expression` | 32 | 24 |
| `Type` | 32 | 24 |
| `Done` | 3 | 2 |

`Analysed` keeps the failure beside an `Optional`, whose own flag pads
a 16-byte handle to 24 before the failure's byte; `expected` keeps one
discriminant.  Results live on the stack for one call, so the 8 bytes
cost little, and the allowlist stays as it is; folding the failure into
the `Optional`'s flag would close the gap without the header.

## Overload resolution

One resolution is an object (`rules/overload/`, `OverloadResolution`,
[over.match]): the rule that finds the candidates ([over.call.func] in
`function-call.cpp`) passes each to `consider` ([over.match.viable]), then
asks `best_viable_function` ([over.match.best]), which ranks, finds an
ambiguity and reports it; the caller initializes the parameters from the
arguments after.  When more than one candidate is viable by its
parameter count, it forms each argument's implicit conversion sequence
(`implicit-conversion-sequence.cpp`, [over.best.ics], ported from
`sema/overload/`: standard conversion sequences, reference binding, the
ellipsis) into one row per candidate on the scratch stack, and compares
them by [over.ics.rank]; one candidate alone is returned without them, so
its parameters' initialization says why an argument does not convert.  A
sequence the model cannot form yet (a class type: derived-to-base and
user-defined conversions) is refused.  Templates, constraints,
user-defined conversions and deduction guides come with their rules.

## Names and locations

The model never holds a token.  An entity's name is a `Name`
(`model/name.h`, [basic.pre]/4: so far the identifier's number); where it
was written is a `Location` (`model/location.h`), opaque: only the context
makes one, from syntax, and reads it, to report a diagnostic.  Rules hand
the context syntax elements; tokens are read in `syntax/` and in the
context alone.

## Lowering

sema2 has its own lowering, `lower/`, which reads sema2's model alone; the
old `emit/`, `vir-build/` and the old mangler are not used (they read the
old analysis), but the layers under them are: `codegen/gen.h` (building VIR,
signatures, the calling conventions), VIR's passes, the target lowerings,
the object writers, and the Itanium writer and tables
(`include/frontend/itanium/`).  The rules of `rules/` hold here too: one
method per construct, citing the C++ rule whose meaning it implements, the
ABI that decides the bytes (Itanium, the psABIs of STANDARDS.md; a mangling
production quoted as the ABI writes it), `[impl.clang]` where neither says;
typed handles, modern C++.  Code the old lowering has that sema2 needs
(builtins, cleanups, class layout) is ported by cutting its old-model
entry, not copied with it.

`BackEnd` (`lower/back-end.cpp`) is the one place sema2 meets the code
generator's unit, which is the C front end's symbol table today: symbols,
a variable's bytes, a function's VIR; no C AST node.  When the back end has
a symbol table of its own (doc/PLAN-cxx-emit.md U4), that file alone
changes.  Once sema2 covers the language, the old lowering goes with the
old analysis.

## Measurements

`-fcxx-sema2-statistics` prints, after analysis, the representation's sizes
(`context/statistics.cpp`), each table's records, room, record size and
persistent growths (derived from its room: a table doubles from 16
records; realloc may grow one in place), the scratch stack's room and
growths (`context.scratch`, the rules' temporary lists), the heap calls
of the interval (`owned.h`'s `heap_calls`), and analysis's seconds and
instructions: from the first
declaration to the last (`context/measurement.h`), before the report is
written and before lowering; nothing is sampled without the option.
`vtest sema2-model` (ctest `generic.sema2-model`, under a second) compiles
six generated programs of the subset sema2 takes, each at N = 500, 2000,
8000, in process, and prints the table; it fails when a program is not
analysed, its report lacks the interval or the tables, or its temporary
allocations (heap calls less the tables' and the scratch's growths) rise
with N: no temporary is made per declaration, statement or call.  On the
arity workload (N calls of fixed locals) there are none at any N; before
the scratch, each call made two `Expression` arrays and one `Function`
array (2,000 and 1,000 for 1,000 calls), and each declaration one more.

The separate `vtest sema2-model -k depth` workload uses `-O0 -S` to
exercise lowering. With `-fcxx-sema2-statistics` the compiler also reports
`constant-visits` after lowering, outside the analysis interval. The test
adds N ones to a parameter, once with the parameter at the left of the
tree and once at the right. It bounds visits by twice the combined node
count. For N = 32 the two functions took 2,242 visits before caching and
226 afterwards. N = 128 takes 898 visits.

Lowering remembers failed folds in a spare byte of each expression record
(32 bytes before and after on Linux x86-64). A failed probe of a parent
can then stop at a child already known to be nonconstant. Probes inside
a variable's initializer bypass the cache because a read can encounter
an active evaluation. The mark is private to folding and never decides
whether a constant expression is valid.

Two kinds of fact, kept apart.  **Invariants** are `static_assert`s in
`storage/invariants.cpp`: every handle and record is trivially copyable and
destructible, an `Optional` of an index is four bytes.  **Observations**
are the sizes and numbers below: read and compared across commits, never
a threshold in a test (a new rule may rightly grow a record; times depend
on the machine).

Representation at `65716eb9d7` (x86-64, bytes / alignment):

| Type | Bytes | | Record | Bytes |
|---|---:|---|---|---:|
| `Declaration` (any handle) | 16 / 8 | | `ExpressionRecord` | 64 / 8 |
| `Type` | 32 / 8 | | `StatementRecord` | 28 / 4 |
| `Optional<Declaration>` | 24 / 8 | | `DeclarationRecord` | 28 / 4 |
| `Optional<Type>` | 40 / 8 | | `ScopeRecord` | 20 / 4 |
| `Optional<DeclarationIndex>` | 4 / 4 | | `FunctionRecord` | 72 / 8 |
| `Name`, `Location` | 4 / 4 | | `VariableRecord` | 40 / 8 |
| `Run<ExpressionIndex>` | 8 / 4 | | `Parameter` | 48 / 8 |
| `DeclarationDetail` | 4 / 4 | | `TemplateParameter` | 28 / 4 |
| `Context` | 536 / 8 | | `FunctionParameters` | 12 / 4 |

`Type` held an `Optional<Declaration>` (a storage pointer and an index)
for its class: half of an `ExpressionRecord`, of a `VariableRecord`, of a
`Parameter`.  Records now hold a `StoredType` (8 bytes, "Types" below):

| Type | `65716eb9d7` | now |
|---|---:|---:|
| `Type` | 32 | 16 |
| `Optional<Type>` | 40 | 24 |
| `ExpressionRecord` | 64 | 40 |
| `FunctionRecord` | 72 | 48 |
| `VariableRecord` | 40 | 16 |
| `Parameter` (the model's) | 48 | 32 |
| `ParameterRecord` (storage's) | | 20 |
| `StoredType` | | 8 |

Table bytes fell 25-35% in every workload (declarations at N = 8000:
560,064 to 362,688; overloads: 8,922,176 to 5,772,736); instructions per
N stayed within 4%.

Workloads after `b3649d1e8d` (records made, bytes the tables hold,
persistent growths, instructions per N; one run, CPUs 2-7, release build):

| Workload | N | Records | Table bytes | Growths | Instructions / N |
|---|---:|---:|---:|---:|---:|
| declarations: N `int vI;` | 500 | 1009 | 37824 | 17 | 5112 |
| | 2000 | 4009 | 142272 | 21 | 15589 |
| | 8000 | 16009 | 560064 | 25 | 57576 |
| functions: N `int fI(int a) { return a; }` | 500 | 6009 | 227328 | 52 | 18915 |
| | 2000 | 24009 | 909312 | 68 | 60109 |
| | 8000 | 96009 | 3637248 | 84 | 225077 |
| references: N locals from 64 globals | 500 | 3637 | 155072 | 41 | 10772 |
| | 2000 | 14137 | 615872 | 53 | 31554 |
| | 8000 | 56137 | 1902016 | 63 | 115494 |
| nesting: N blocks 8 deep, each from its enclosing one | 500 | 4971 | 146560 | 46 | 3395 |
| | 2000 | 20011 | 582784 | 60 | 3379 |
| | 8000 | 80011 | 2327680 | 74 | 3356 |
| arity: N call statements, 0-7 of 8 locals | 500 | 6931 | 310848 | 43 | 7199 |
| | 2000 | 27205 | 1154624 | 49 | 6811 |
| | 8000 | 108205 | 4595264 | 57 | 6985 |
| overloads: N calls of 8 overloads, 8 locals | 500 | 8455 | 582720 | 46 | 10345 |
| | 2000 | 33229 | 2237504 | 52 | 10164 |
| | 8000 | 132229 | 8922176 | 60 | 10084 |

What they showed then: records and bytes grow linearly, growths
logarithmically.  Where a region's names grow with N (declarations,
functions, references) instructions per N grow about fourfold for each
fourfold N: analysis is quadratic in a region's size, as the scope code
reads (a redeclaration check and each lookup walk the region's member
list).  Where they do not (nesting, arity, overloads) the cost per N is
flat.  (`65716eb9d7` was quadratic in a block's size as well: a
declaration statement walked its whole block; `b3649d1e8d` walks only what
the declaration added, and references at N = 8000 fell from 247,491 to
115,494 instructions per N.)

At the end of #1489 (the same columns):

| Workload | N | Records | Table bytes | Growths | Instructions / N |
|---|---:|---:|---:|---:|---:|
| declarations | 500 | 1510 | 38720 | 22 | 1,689 |
|  | 2000 | 6010 | 149312 | 28 | 1,667 |
|  | 8000 | 24010 | 591680 | 34 | 1,652 |
| functions | 500 | 7010 | 167936 | 58 | 5,330 |
|  | 2000 | 28010 | 671744 | 76 | 5,274 |
|  | 8000 | 112010 | 2686976 | 94 | 5,248 |
| references | 500 | 4202 | 103488 | 46 | 3,453 |
|  | 2000 | 16202 | 410688 | 60 | 3,268 |
|  | 8000 | 64202 | 1246272 | 72 | 3,210 |
| nesting | 500 | 5469 | 99072 | 51 | 3,519 |
|  | 2000 | 22013 | 393984 | 67 | 3,508 |
|  | 8000 | 88013 | 1573632 | 83 | 3,498 |
| arity | 500 | 6976 | 149312 | 44 | 6,067 |
|  | 2000 | 27250 | 538432 | 50 | 5,906 |
|  | 8000 | 108250 | 2135872 | 58 | 5,861 |
| overloads | 500 | 8501 | 272832 | 47 | 8,060 |
|  | 2000 | 33275 | 1030592 | 53 | 7,876 |
|  | 8000 | 132275 | 4102592 | 61 | 7,820 |

Every workload is now flat in N: lookup is a probe of the name index
(`2df8a15b7c`, `49cedfebd1`), not a walk of a region's members.  At
N = 8000 against `b3649d1e8d`: declarations 57,576 -> 1,652
instructions per N, functions 225,077 -> 5,248, references 115,494 ->
3,210, overloads 10,084 -> 7,820, arity 6,985 -> 5,861; nesting 3,356 ->
3,498 (the index's insertions).  Records: `ExpressionRecord` 28 bytes,
`StatementRecord` 16, `DeclarationRecord` 32 (its `same_name` link),
`Context` 440.

Reproduce: `cmake --build --preset vcc && build/linux/src/vtest
sema2-model [-k WORKLOAD]`; one file: `v++ -std=c++20 -fsyntax-only
-fsema2 -fcxx-sema2-statistics F.cpp`.  The generated sources stay in
`build/vtest-sema2-model/`.

### Interning (T1)

`CompoundTypeRecord` is 12 bytes; `StoredType` stays 8 and `Type` 16.
The six `vtest sema2-model` workloads make no compound type and stay
within 0.5% of S2-A's instructions per N at N = 8000 (declarations 1,653,
functions 5,227, references 3,209, nesting 3,497, arity 5,886, overloads
7,853).  The interner alone (a scratch program over `Type::pointer_to`,
user-space instructions, one run on one CPU, release build): a type
already interned costs about 107 instructions (`int*` made 100,000
times), a new one about 214 with the index's rehashes (100,000 levels of
pointer); the same 100,000 levels made again cost about 104 each and make
no record.  100,000 types grew the peak RSS by 2.3 MB: 131,072 records of
12 bytes and 262,144 slots of 4.

### cv-qualification (T2)

`StoredType` stays 8 bytes and `CompoundTypeRecord` 12.  `vtest
sema2-model` at N = 8000, one run: declarations 1,686, functions 5,249,
references 3,243, nesting 3,531, arity 5,923, overloads 7,894
instructions per N, 0.4-2% above T1's, within what one run on a shared
machine varies by; the workloads make no qualified type.

### Declarators (T3)

`vtest sema2-model` at N = 8000, one run: declarations 1,693, functions
5,351, references 3,251, nesting 3,539, arity 5,933, overloads 7,907
instructions per N (T2: 1,686, 5,249, 3,243, 3,531, 5,923, 7,894; the
functions workload 2% above, the others within 0.5%): a declarator is
now composed with its type, one recursive call per level.

### References (T5)

`vtest sema2-model` at N = 8000, one run: declarations 1,699, functions
5,362, references 3,263, nesting 3,551, arity 5,972, overloads 7,954
instructions per N (T4: 1,693, 5,351, 3,251, 3,539, 5,933, 7,907;
within 0.7%).  A first version that looked at every candidate's
parameters in the call rule cost overloads 36% (10,745): the check
moved into `exact_match`, which reads those parameters already, and
`Type::as_reference` tests the form inline before the table.

### Arrays (T6)

`vtest sema2-model` at N = 8000, one run: declarations 1,700, functions
5,507, references 3,287, nesting 3,575, arity 6,092, overloads 8,112
instructions per N (T5: 1,699, 5,362, 3,263, 3,551, 5,972, 7,954;
functions +2.7%, arity and overloads +2%, the rest within 0.7%): the
declarator's walk over its suffixes, a call argument's and an
initializer's array test.  A first version that read each argument's
type in a loop of its own, apart from the class test, and called
`as_array` out of line cost arity and overloads 8-9%.

### Abstract declarators (T7)

`vtest sema2-model` at N = 8000, one run: declarations 1,700, functions
5,539, references 3,287, nesting 3,575, arity 6,092, overloads 8,112
instructions per N (T6: the same but functions 5,507, +0.6%).

### Parameter adjustments (T8a)

`vtest sema2-model` at N = 8000, one run: declarations 1,700, functions
5,533, references 3,287, nesting 3,575, arity 6,098, overloads 8,120
instructions per N (T7: 1,700, 5,539, 3,287, 3,575, 6,092, 8,112;
within 0.1%).

### Function types (T8b)

`vtest sema2-model` at N = 8000, one run: declarations 1,700, functions
5,551, references 3,287, nesting 3,575, arity 6,098, overloads 8,120
instructions per N (T8a: functions 5,533, +0.3%; the others
unchanged): the workloads declare no function type.

### Function pointers (T9)

`vtest sema2-model` at N = 8000, one run: declarations 1,700, functions
5,572, references 3,287, nesting 3,575, arity 6,098, overloads 8,120
instructions per N (T8b: functions 5,551, +0.4%; the others
unchanged).

### Typedef-names (T10)

`vtest sema2-model` at N = 8000, one run: declarations 1,712, functions
5,539, references 3,299, nesting 3,587, arity 6,098, overloads 8,120
instructions per N (T9: 1,700, 5,572, 3,287, 3,575; +0.7%, -0.6%,
+0.4%, +0.3%).  The same binary measures the same each run, but an
edit that changes no work done moves these by up to 30 (skipping the
new test on every declarator measured 1,741): this is code layout,
within the noise.

### Redeclarations (T11)

`vtest sema2-model` at N = 8000: declarations 1,717 (T10: 1,712; the
call measured 1,735 out of line, so the array test is made in line
first), the others unchanged.

### Pointer conversions (T12)

`vtest sema2-model` at N = 8000: declarations 1,717, functions 5,536,
references 3,300, nesting 3,588, arity 6,087, overloads 8,107 (T11:
1,717, 5,539, 3,299, 3,587, 6,098, 8,120).  With the conversion test
before the identity and as_pointer out of line, arity and overloads
measured 6,217 and 8,273 (+2%): as_pointer is in line now and the
identity is tested first.

### Address and indirection (T13)

`vtest sema2-model` at N = 8000: declarations 1,717, functions 5,541,
references 3,305, nesting 3,593, arity 6,105, overloads 8,129 (T12:
1,717, 5,536, 3,300, 3,588, 6,087, 8,107; at most +0.3%).

### Mangling (T14)

`vtest sema2-model` at N = 8000: unchanged from T13 (no workload
lowers a compound type).

### Lowering pointers (T15)

`vtest sema2-model` at N = 8000: unchanged from T14 (the workloads
measure the analysis).

### Integral conversions (T17)

`rules/conversion/`: [conv.rank], [conv.prom], [conv.integral] and
[conv.bool], ported from the old analysis's algorithm
(`sema/expression/standard-conversions.cpp`) onto the model; integer
literals of every type, every integer width lowered.  The floating-point
conversions, enumerations and bit-fields are refused until the model has
them; the usual arithmetic conversions come with the first operator.
`vtest sema2`: 21,523 -> 21,470 refusals, 6 agree, 0 wrong.
`vtest sema2-model` at N = 8000: declarations 1,720, functions 5,541,
references 3,309, nesting 3,597, arity 6,118, overloads 8,140 (T13:
1,717, 5,541, 3,305, 3,593, 6,105, 8,129; at most +0.2%).

Diagnostics in clang's words (T17): an initialization with no conversion
says what it initializes ("cannot initialize a variable of type 'int *'
with an lvalue of type 'const int *'", "... return object ...", "no
matching function for call to 'f'"), with the first difference of two
function types; a narrowing integral conversion of a known constant
warns (-Wconstant-conversion); a negative array bound names its array.
Types are spelled as clang does (`int (*)(int)`, `std::nullptr_t`).  The
text is built in a fixed buffer, only when a diagnostic is reported:
nothing is allocated, and what a call's arguments carry for one is the
callee's syntax element.  `vtest sema2-model`: 1,720, 5,551, 3,323,
3,611, 6,144, 8,170; a profile of 200,000 calls puts sema2's functions at
-0.2 instructions a call against T17's first commit, the rest of the
difference in the lexer and parser of the two builds.

### Operators (T18)

The binary operators of integral operands ([expr.mul], [expr.add],
[expr.shift], [expr.rel], [expr.eq], [expr.bit.and], [expr.xor],
[expr.or]), the usual arithmetic conversions ([expr.arith.conv], the old
analysis's algorithm), the unary +, -, ! and ~ ([expr.unary.op]/7-/10),
parenthesized expressions, character and boolean literals.  Constants fold
through `common::integer_operate` (constant-arithmetic.h) in one place,
`SourceReader::binary_value`/`unary_value`, for the analysis and the
lowering alike; an operation with undefined behaviour ([expr.pre]/4,
[expr.mul]/4, [expr.shift]/1) is no constant expression ([expr.const]/5.7).
Diagnostics are clang's: "invalid operands to binary expression", "invalid
argument type ... to unary expression", "constexpr variable 'x' must be
initialized by a constant expression" with its note (the operation, or the
variable read and where it was declared), -Wdivision-by-zero,
-Wshift-count-negative, -Wshift-count-overflow, -Winteger-overflow (from
one post-order walk of a full-expression, only when it applied an
operator), -Wunused-value and -Wunused-comparison.  Not yet: pointer
operands of +, - and comparisons, floating-point operands, &&, ||, ?:,
assignments.  `vtest sema2`: 21,470 -> 21,263 refusals, 7 agree, 0 wrong.
`vtest sema2-model` at N = 8000: 1,720, 5,558, 3,322, 3,614, 6,189, 8,209.
[ext:gnu_int128]: `__int128`, `signed __int128` and `unsigned __int128`
are types (a row each in Table 14's keys, mangled `n` and `o`); a constant
of them that fits 64 bits folds, an operation on one does not yet, and
their objects are not lowered (VIR's builder has no 128-bit scalar).

### Floating point (T19)

float and double are in the model: a value is the bits of a double
holding it (a float's exactly), as the old analysis kept them.  Floating
literals ([lex.fcon]), [conv.fpprom], [conv.double], [conv.fpint] both
ways, [conv.bool] of a float, floats through an ellipsis ([expr.call]/12),
the usual arithmetic conversions and the operators `* / + -`, the
comparisons and unary `+ - !` on them.  Folding is `float_operate` /
`float_compare` (ported from the old `fold_binary`; nothing folds after a
floating-point pragma), conversions the old `arithmetic_value`'s rules;
lowering is VIR's F32/F64 arithmetic, `fcmp` and conversions.  Clang's
diagnostics: "invalid operands" of `%`, shifts and bitwise operators,
"invalid argument type" of `~`, the constexpr notes "division by zero",
"floating point arithmetic produces a NaN", "value X is outside the range
of representable values", -Wliteral-conversion and
-Wimplicit-const-int-float-conversion, the numbers printed as APFloat's
`toString`.  long double (x87 on x86-64) is a refusal: its literals,
conversions and operators.  vtest sema2: 21,260 -> 21,213 refusals.

### Variable length arrays (T20)

[ext:clang_vla], ported from the old analysis's rules: a variable's
array whose bound is no constant expression has the type
`VariableLengthArray` (a compound record whose `bound` is the bound's
expression, converted to std::size_t), with clang's
-Wvla-cxx-extension and the notes of why the bound is not constant.
Clang's errors where none may be: at file scope, `static`, initialized;
an array of them, a parameter's or a member's stays a refusal.  Lowering
follows the old vir-build's `variable_array`: the bound evaluated at the
declaration, `stack_allocate` of its bytes, a `stack_save` before a
block's first and `stack_restore` where the block ends.  Local arrays of
constant bound are frame slots now, and an array argument decays to a
pointer before overload resolution ([over.ics.scs]/3: an Exact Match).
vtest sema2: 21,213 -> 21,203 refusals.

### Casts (T21)

The cast notation, the functional notation of one expression (a
keyword's `T(e)`, which parses as a call, too) and `static_cast` and
`reinterpret_cast`, as the old analysis's `explicit_conversion`: its
branches in its order, each whose types sema2 has no model of yet (a
reference, a class, an array, an enumeration, between pointers, between
a pointer and an integer by `reinterpret_cast`, `const_cast`,
`dynamic_cast`) a refusal where it stands.  An arithmetic cast is the
standard conversion it performs, marked explicit (a constant's note
shows the cast's type, not the variable's, as clang), `(void)e` the
conversion `ToVoid` that lowering discards; clang's "static_cast from
'T' to 'U' is not allowed" and its reinterpret_cast twin, "excess
elements in scalar initializer".  An incomplete variable gets clang's
messages too.  vtest sema2: 21,203 -> 21,178 refusals, one run more
agreeing.

### _Float16 and __bf16 (T22)

[ext:clang_float16]: the keywords are types alone (beside Table 14's key,
which has no room for them and whose rows they join none of), printed
and mangled as clang (`DF16_`, `DF16b`), so typedefs, pointers and
functions of them declare.  Their values are not in the model (VIR has no
16-bit scalar): a conversion of one, an operator on one and lowering one
are refused, as long double's are, through `unmodelled_floating`.  The
clang tests' refusals stay 21,178: the intrinsic headers' typedefs that
stopped at the keyword stop at their vector attribute now.

### static_assert, alias and empty members, extern "C" (T23)

`static_assert` at namespace, class and block scope ([dcl.pre]/6), the
old analysis's rule with clang's messages: "static assertion failed",
"due to requirement 'E'" (E printed as clang prints expressions: implicit
conversions left out, literals canonical, casts as written, parentheses
by precedence), ": message" (concatenated pieces joined), the note
"expression evaluates to 'L op R'" of a binary operator's operand values
(a character as 'b' (0x62, 98)), and "static assertion expression is not
an integral constant expression" with the evaluator's notes, which now
include "non-constexpr function 'f' cannot be used in a constant
expression".  A member alias-declaration and an empty member declaration
are analysed.  `extern "C"` / `extern "C++"` ([dcl.link]): a namespace
member declared inside has C language linkage, its symbol the identifier
(a class member's is ignored, /5); a declaration directly contained is
treated as extern (/8); another language is clang's "unknown linkage
language".  vtest sema2: 21,178 -> 20,840 refusals, four runs more
agreeing.

### Assignment (T24)

[expr.ass], the old analysis's rule on sema2's model: `=` converts the
right operand as copy-initialization does ([expr.ass]/3), `op=` is
E1 = E1 op E2 with E1 evaluated once (/6: an `Assigned` value stands for
E1's inside E1 op E2, and the lowering reads E1's object once), the
result an lvalue of the left operand. Lowering emits the right operand
before forming the left place (/1). A scoped assignment holds the right
operand and its value together, plus the old left value for a compound
assignment. Nested assignments restore the enclosing state on scope exit.
clang's messages: "cannot assign
to variable 'x' with const-qualified type", "expression is not
assignable", "array type 'T' is not assignable", the C-shaped
"incompatible ... assigning to 'T' from 'U'" family, "a constant
expression cannot modify an object that is visible outside that
expression" ([expr.const]/5.16), and -Wdeprecated-volatile of a used
volatile assignment's result (/5).  A pointer += or -= waits for pointer
arithmetic, a class's assignment for overload resolution.  vtest sema2:
20,840 -> 20,797 refusals.

### Type traits (T25)

[ext:clang_type_traits], the old analysis's ext/clang/type-traits.cpp and
class-traits.cpp for the types the model has: the traits of a type's
category, `__array_rank`, `__is_same`, and the class properties trivial,
trivially copyable and destructible, standard layout, POD, literal,
aggregate, empty, polymorphic, abstract, final, virtual destructor and
destructible.  A class of the model has only implicit special members and
no virtual function, base or default member initializer, so it is
trivial; its other properties are its members' and their accesses (now
recorded on the class).  A trait is a `TypeTrait` expression, a constant
that keeps its keyword and types (a side table) so that a failed
static_assert prints it as clang does; parentheses are recorded too.
clang's errors: an incomplete class (with the forward declaration noted)
and the number of arguments.  Checked against clang's answers for every
trait of 50 types (2,221 answers; 1,600 checked in as
sema2-type-trait-answers.cpp).  vtest sema2: 20,797 -> 20,293 refusals.

### noexcept (T26)

[except.spec] and [expr.unary.noexcept]: a function declarator's
noexcept-specifier (`noexcept`, `noexcept(constant-expression)`, and
`throw ( )`, which clang still takes as noexcept in C++20) is part of the
function type ([dcl.fct]/8: two more function kinds in the type interner,
printed `void () noexcept`, mangled `Do`), so redeclarations must agree
and a pointer to a noexcept function converts to a pointer to a function
([conv.fctptr]) but not the reverse.  `noexcept(e)` is a bool constant
that keeps its operand (for static_assert's message); a call of a
function that is not noexcept is the only potentially-throwing
expression the model has ([except.spec]/6).  clang's errors: an argument
that narrows to bool or is not a constant, a redeclaration that adds or
drops noexcept, the conversion's "different exception specifications";
its -Wunevaluated-expression for an operand with an assignment.  vtest
sema2: 20,293 -> 20,171 refusals.

### Enumerations (T27)

[dcl.enum] and [enum.udecl], ported from the old analysis's rules
(`rules/declaration/enum-specifier.cpp`).  The model has enumerations
(`TypeForm::Enumeration`, whose `StoredType::which` is the underlying
type, so lowering and the value conversions read an enumeration's values
as that type; `model/enumeration.h`) and enumerators (a constant;
`ExpressionKind::Enumerator` names one).  Unscoped and scoped
enumerations, enum-bases, opaque-enum-declarations, redeclarations
([dcl.enum]/3), the enumerators' values and their types before the
closing brace (/5), the underlying and promotion types clang picks for
one not fixed (/7, [conv.prom]/3), the values' width (/8, a cast outside
them is no constant).  An enumeration in a class or a class template's
body is analysed as one.  Conversions and operators: [conv.prom]/3, /4,
the usual arithmetic conversions, a scoped enumeration compared only with
its own type ([expr.arith.conv]/1.1), the casts of [expr.static.cast]/9,
/10.  Qualified names through `rules/basic/qualified-lookup.cpp`
([basic.lookup.qual]: `::`, a namespace, a class, an enumeration, a
typedef-name of one).  `using enum` declares `DeclarationKind::Using`
records, names that lookup resolves to the enumerator they stand for and
that are no member of their scope's list.  clang's words for each error
and its -Wenum-too-large and -Wredeclared-class-member
(`src/test/diag/sema2-enum-*.cpp`, line for line as clang's); run test
`src/test/cxx/run/sema2-enumerations.cpp`.  Not yet: attributes on an
enumeration or an enumerator, a nested-name-specifier in an enum-head,
an opaque unscoped declaration that declares, an enumeration named in its
own enumerator-list, `_BitInt` bases, enumerations of a template
specialization.  vtest sema2: 12 -> 16 agree, 20,171 -> 19,906 refusals.

### Placeholders and decltype

A variable's `auto` ([dcl.type.auto.deduct]): the decl-specifiers mark
where it was written, the declarator builds its type around
`Type::placeholder()`, and the variable's initializer (`= E` or `(E)`),
analysed once, replaces it as a call `f(E)` would deduce `U`: cv `auto`
decays and drops the top-level cv-qualifiers, cv `auto *` takes the
pointee, cv `auto &` the type itself, `auto &&` an lvalue reference for an
lvalue.  Every declarator of the declaration must deduce one type
([dcl.spec.auto.general]/7).  `decltype(E)` ([dcl.type.decltype]/1): the
named variable's, function's or data member's declared type for an
unparenthesized name or member access, otherwise the expression's type
with `&&` for an xvalue and `&` for an lvalue.  Not yet: a function's
deduced return type, a parameter's `auto`, `decltype(auto)`, a braced
initializer (`std::initializer_list`), a type-constraint, and `auto n =
n;` ([dcl.spec.auto.general]/11: the initializer is analysed before the
variable is declared, so an outer `n` is found).  Tests:
`src/test/cxx/run/sema2-auto.cpp`, `src/test/diag/sema2-auto-ill-formed.cpp`.
vtest sema2: 18,925 -> 18,800 refusals; runs first refused at
[dcl.spec.auto] 73 -> 59, at [dcl.type.decltype] 36 -> under 13.

### Deleted definitions

`= delete` ([dcl.fct.def.delete]): a function record is marked deleted
and defined without a body (no symbol).  Its definition must be the first
declaration (/4); its parameters' classes may be incomplete (/2).  A
deleted function takes part in overload resolution; when it is chosen,
the call is ill-formed with clang's notes on every candidate.  Naming it
anywhere else is ill-formed too (/2).  Not yet: `= delete("reason")`.
A deleted constructor or destructor stays refused: their implicit uses
([class.dtor]/6, [class.default.ctor]/2) are not checked yet.  Tests:
`src/test/diag/sema2-deleted-ill-formed.cpp`,
`src/test/cxx/run/sema2-deleted.cpp`.  vtest sema2 (measured before
#1504, which added constructors): 18,800 -> 18,783 refusals; after it,
with both: 28 agree, 0 wrong, 16,016 refusals.

### Defaulted definitions

`= default` ([dcl.fct.def.default]) of a default constructor or a
destructor in its class: not user-provided (/5), so the class's record
keeps them trivial as the implicit ones would be ([class.default.ctor]/3,
[class.dtor]/8: subobjects and virtualness decide at the closing brace),
default- and value-initialization do what the implicit default
constructor does (`Class::default_constructor_is_implicit`), and the
implicit-deletion rule of [class.default.ctor]/2 applies at a use, with
clang's "explicitly defaulted function was implicitly deleted here".
Lowering calls the implicit members (`Class::provided_destructor` is none
for a defaulted destructor).  `__is_trivially_destructible` now asks the
class (it answered true for every class).  A defaulted copy or move
constructor is chosen by overload resolution as a declared one (so a
move constructor still deletes the implicit copy, [class.copy.ctor]/6)
and copies the object's bytes as the trivial implicit one; a defaulted
copy assignment operator is not counted as declared, so the implicit
assignment's rules apply ([class.copy.assign]/12).  Copy constructors
stay trivial unless another is user-provided ([class.copy.ctor]/11).
Not yet: a defaulted move assignment, comparison operators
([class.compare.default]), a definition defaulted outside its class
(user-provided), clang's -Wdefaulted-function-deleted.  Tests:
`src/test/cxx/run/sema2-defaulted.cpp`,
`src/test/cxx/run/sema2-defaulted-copy.cpp`,
`src/test/diag/sema2-defaulted-ill-formed.cpp`.  vtest sema2: 16,016 ->
15,918 refusals (default constructor and destructor) -> 15,878 (copy and
move); runs first refused at [dcl.fct.def.default] 29 -> 18 -> 12.

### Logical operators, the conditional operator, comma and if

`&&` and `||` ([expr.log.and], [expr.log.or]) contextually convert both
operands to bool ([conv]/5) and are a `Logical` node; `?:` ([expr.cond])
is a `Conditional` node of operands already of the result's type: two
glvalues of one type and category (/5), two void operands (/2.2), the
same type (/7.1) or arithmetic and enumeration operands after the usual
arithmetic conversions (/7.2); `,` ([expr.comma]) is a `Comma` node of
the right operand's type and category.  All three are constant
expressions when their evaluated operands are, and lowering branches
(the value through a slot that `promote` makes SSA).  The `if`
statement ([stmt.if]) with an init-statement and an else part is a
`StatementKind::If`; each substatement is a block scope
([stmt.select]/2), the init-statement's objects end with the statement.
clang's messages: "value of type '{}' is not contextually convertible to
'bool'", "invalid operands to binary expression", "right/left operand to
? is void, but ...", and -Wunused-value's "left operand of comma
operator has no effect" (of a literal, a variable or an enumerator).
Not yet: a class operand of `?:`, pointer operands
of `?:` (/7.3-/7.5), a temporary of an operand only one path evaluates,
a condition that declares a variable, `if constexpr`, `switch`.  Tests:
`src/test/cxx/run/sema2-logical-operators.cpp`,
`src/test/cxx/run/sema2-if.cpp`,
`src/test/diag/sema2-logical-operators-ill-formed.cpp`.  vtest sema2:
15,878 -> 15,611 refusals; 28 -> 31 runs agree with clang.

### Conversion functions

A conversion function ([class.conv.fct]) is a function named
`Name` "operator" for all of them; `declared_return_type` is the type it
converts to, and what tells two of a class apart.
`rules/class/conversion-functions.cpp` declares it.
`UserConversionRules` (`rules/overload/user-conversion.h`) chooses the
conversion of an object: to a class ([over.match.copy]), a value
([over.match.conv]), a reference bound directly ([over.match.ref]), an
integral type contextually ([conv]/5), a function a call goes through
([over.call.object]/2).  `BuiltInCandidates`
(`rules/overload/built-in-candidates.h`) are [over.built]'s candidates of
an operator, their operand types taken from the conversion functions.
Conversion function templates are deduced by [temp.deduct.conv].  Not yet:
`E.B::operator T()`, a class operand of `?:`, a surrogate beside an
`operator()`, a function template's argument deduced from a base class.

### Anonymous unions and structs

`Class::anonymous_object()` is the unnamed member or variable an anonymous
union ([class.union.anon]) or struct is of; its members are declared in the
enclosing scope as introductions, like a using-declaration's
(`rules/class/anonymous-unions.cpp`).  A member access goes through the
unnamed object; a constructor initializes the members of one as the class's
own (`this` in their default member initializers is the unnamed object); an
aggregate's designator may name such a member.  A union's defaulted copy
members copy its bytes.  Not yet: a storage class or a base class of an
anonymous struct, a block's `static` one, a cv-qualified or dependent
variable.  Programs that compile: 1304 -> 1326.

### Loops, switch, break, continue, ++ and --

`while`, `do` and `for` ([stmt.iter]) are `While`, `Do` and `For`
statements of a bool condition (none of a `for` without one), a body
that is its own block scope and of a `for` its init-statement and
expression; `switch` ([stmt.switch]) is a `Switch` of the promoted
condition (a scoped enumeration's stays) and a body whose `Case`
statements (`each_case`) carry their values converted to that type;
`Break` and `Continue` are checked against `Context::nesting`.  Lowering
keeps a stack of jump targets (each with the live objects' mark it
destroys back to) and lowers a switch to VIR's `switch`.  `++` and `--`
([expr.pre.incr]) are `x += 1` and `x -= 1`; the postfix forms
([expr.post.incr]) a `PostIncrement` of the old value.  clang's messages
for a break or continue outside a loop, a case outside a switch,
duplicate case values and default labels, and a condition of other than
integer type.  Not yet: a range-based for, a condition that declares a
variable, a case label in a nested if or loop (Duff's device), GNU case
ranges, attributes on statements (`[[fallthrough]]`), a case value of
another enumeration, ++ of a bool, a pointer or a class.  Found on the
way: an unqualified name of a member was not access checked (now as a
qualified one, protected through the implicit object), and clang's note
for a private member named through a derived class is the member's own
access.  Tests: `src/test/cxx/run/sema2-loops.cpp`,
`src/test/cxx/run/sema2-switch.cpp`,
`src/test/diag/sema2-loops-ill-formed.cpp`,
`src/test/diag/sema2-access-unqualified.cpp`.  vtest sema2: 15,611 ->
15,496 refusals; 31 -> 32 runs agree with clang.

### Statement attributes

A statement's attribute-specifier-seq ([dcl.attr.grammar]/5) is read by
`syntax::each_attribute` (`[[...]]`, `using` prefixes, scoped tokens and
GNU's `__attribute__`).  `fallthrough` (std, `clang::`, `gnu::`, GNU's)
makes a `Fallthrough` null statement: outside a switch, with arguments,
or on a statement that is not null, it is clang's error; a block's
fallthrough statement followed by a statement that is not a case label,
or last in the switch's body, gives "fallthrough annotation does not
directly precede switch label" ([dcl.attr.fallthrough]/1; one last in
another block is not checked).  `likely` and `unlikely` are accepted as
hints (VIR's `brif` could carry them; the builder has no way yet).  The
parser leaves out attributes clang does not know, and rejects
`[[fallthrough(1)]]` and likely with unlikely itself, in its own words
rather than clang's.  Not yet: any other attribute on a statement
(`assume`, `musttail`, ...).  Tests: `src/test/cxx/run/sema2-switch.cpp`,
`src/test/diag/sema2-statement-attributes-ill-formed.cpp`,
`src/test/diag/sema2-fallthrough-placement-ill-formed.cpp`,
`src/test/diag/sema2-fallthrough-last-ill-formed.cpp`.  vtest sema2:
32 -> 33 runs agree (statement attributes are rarely what the suite
first refuses: the bodies of its functions are refused earlier).

### Review fixes on #1511

Twelve findings of the review, each checked against clang and fixed:
a discarded temporary (a comma's left operand) joins the full-expression's
live temporaries ([class.temporary]/4); multi-declarator `auto` compares
U, the type that replaces the placeholder, and uses T' for the variable
([dcl.spec.auto]/7); a deduced variable named in its own initializer is
found through lookup ([basic.scope.pdecl]/1, [dcl.spec.auto]/11); a case
label past an initialized declaration ([stmt.dcl]/3) and a case value
the switch's type cannot represent ([stmt.switch]/2) are errors; a
controlling statement's names redeclared in the controlled statement's
outermost block ([basic.scope.block]/3); a defaulted constructor or
assignment operator keeps its declaration's access and parameter type
through overload resolution before the implicit path is taken; scoped
enumerations in `?:` ([expr.arith.conv]/1.1); a fallthrough statement
last in a nested block or an if is checked against what follows, and in
a loop's body it is an error; attribute names are classified by
`SourceReader::attribute_kind`; duplicate case values are found by one
sort, and lowering places case labels by a cursor (a 20,000-case switch:
0.47 s to 0.10 s).  The block redefinition and constructor access
messages are clang's now.

### Skia (2026-12-23)

Skia's 551 C++ files with `-fsema2`, against main before the change: 1,509
-> 1,280 G instructions (-15.2%), every object identical.  On a sample of
69 of them: `-c` 200.8 -> 170.4 G (-15.1%), `-fsyntax-only` 181.4 -> 151.6 G
(-16.4%), mean peak memory 94.2 -> 88.5 MB, the largest 167 -> 156 MB.
What gave it: a cache of recent identifiers and in-line token and keyword
tests in the parser, a filter of the names a scope has
(`Storage::names_first`), attribute rules that keep their
name's length (`std::string_view`), where each comparison was a `strlen`; for
memory, piece ends only for tokens of several pieces, a declarative
region's by-name index made when first asked for, and the flags of
`FunctionRecord` and `VariableRecord` together.  No analysis function has
more than 1.2% of the instructions after it.  `SyntaxNode` stays at 20
bytes: 16 would leave 17 bits for the number of children, and an
initializer-list may have more.

### Accessors in line (2026-12-23)

A quarter of the analysis was in `storage/model.cpp`, most of it in
accessors of a few instructions that no other file could have in line.  57
of the hottest, those that only read a record or test a kind, are in
`storage/model-inline.h` now, declared `inline` in `model/`: a file that
calls one without the storage in view does not compile.  Skia's 551 files:
1,277 -> 1,209 G instructions (-5.3%), `-fsyntax-only` 1,189 -> 1,122 G
(-5.6%), objects identical, `v++` 1.1% larger; the old analysis takes
1,103 and 983 G.  What is left out of line is spread thin: no function of
under 260 bytes has more than 1.4% of the analysis.

### Tokens, and what a cache of substitutions would give (2026-12-23)

- The preprocessor's temporary text (macro expansions) was never emptied in
  C++: `TokenStream::make_more_c` held it for the whole step, the only time it
  can be.  It is held from the step's second token on: Skia's sample 88.0 ->
  78.6 MB of peak memory on average, -10% page faults.
- A cycle profile showed loads waiting for narrower stores just made, which
  an instruction count does not: a token is converted in registers and stored
  once, `read_c` writes in its caller's place, `Checked` is one word.  With a
  loop for the ASCII characters of a string: -1.7% instructions.
- Not done: remembering what an alias template's use and a default template
  argument stand for.  82% and 76% of those with concrete arguments are asked
  again, but a cache of every one, without the conditions correctness needs (a
  lambda, a `decltype` of a call), gave 1.8% of the instructions and no cycles.
  Concepts' satisfaction is remembered already.  The parser reads 0.3% of its
  tokens twice.

### Overload sets (2026-12-24)

`rules/overload/better-function.h` is [over.match.best]/2's one owner: calls,
operators, user-defined conversions and converting constructors compare two
viable functions through it.  Beside a function that takes the arguments
exactly no template is deduced, and the first argument without a conversion
sequence ends its candidate, as clang does.

Argument-dependent lookup compared each declaration with every one that
unqualified lookup had found, so N calls of N overloads took N^3 steps.  A
declaration met in order is now known by its scope and index.  N calls of N
overloads, `-fsyntax-only`, M instructions (the `vcc` preset):

| N | functions | function templates | clang++-23 (functions, templates) |
| --- | --- | --- | --- |
| 300 | 3,280 -> 438 | 3,413 -> 550 | 1,665, 837 |
| 400 | 7,532 -> 767 | 7,759 -> 957 | 2,920, 1,469 |

Six standard headers: 1,873 -> 1,821 M; `<ranges>`: 1,470 -> 1,407 M.

## With the parser

Semantic availability is kept apart from semantic scheduling: sema2 can
be there when the parser needs it, and is idle while the parser parses.
The parser runs on its own lookup (`DeclaredNames`, which answers what a
name is from the syntax alone); the driver makes a `sema2::Analysis`
once the parse is complete, and `finish` analyses the translation unit's
declarations in one traversal, then lowers.  An ordinary compilation
analyses once.

Analysing each declaration as the parser finishes it was built and
measured (#1503, 2026-12-20) and rejected: on 60,000 generated
declarations sema2 accepts (`-fsyntax-only`, one CPU, perf stat -r 8,
one binary) it costs 8.6% more cycles (1778M) than one traversal after
the parse (1638M) for the same instructions: 26% more L1
instruction-cache misses and 40% more branch misses, from going back and
forth between the parser's code and sema2's, and no fewer data-cache
misses.  Batches of 1024 declarations leave +2% (1670M) for a size to
tune.  Peak RSS is the same (126 MB).  (Clang's parser calls Sema per
construct and builds no separate syntax tree, so its trade-off is not
this one.)

What the parser decided about a node goes with the node: `SyntaxFact`
(`parse.h`), 16 bits that fit `SyntaxNode`'s padding, set by
`finish_node` and read with `has(fact)`.  A rule reads the fact instead of
searching the children for it again.  So far: `PlaceholderParameter` (the
declaration declares an abbreviated function template, [dcl.fct]/18),
`StructuredBinding`, and `Constructor` (the declarator has no
type-specifier and names its class's constructors, [class.ctor]/1), which
`DeclaratorMeaning::names_constructor` carries to the class, friend and
template rules; the first two: 0.6% fewer instructions on 80,000 generated
declarations, 0.3% on eight of libstdc++'s headers (`-fsyntax-only`).
`GlobalNamespace` (a nested-name-specifier starts at a namespace found in
the global one: `std::`) and `Call` (the callee names no type) save
sema2 the parser's lookups; with three searches of sema2's own cut
short, 2.1% fewer instructions and 2.8% fewer cycles on those headers.
A fact is added with the rule that reads it.  Where a declaration is (in
a class, a block, a template) is no fact: the current scope answers it,
also in an instantiation, where the place in the source does not.

When something needs analysis before the end, `Analysis` gets a cursor
over the completed top-level declarations that only moves forward
(`flush_through(declaration)`), advanced by:

- a parser question `DeclaredNames` cannot answer: whether a name is a
  template or a type where that needs types (a member template through
  an object of a non-dependent type, `decltype(e)::name`).  Measured
  2026-12-20 over `vtest sema2`'s 98 not-parsed runs: about 4 parser
  errors on lines clang accepts come from a name the table classifies
  wrongly, one of which (`cwg4xx.cpp:645`) may need a type.  An answer
  goes into the lookups journal, so a cached parse stays checkable.
  Flushing the declarations before does not answer a question about the
  declaration being parsed (`Widget obj; obj.member<int>();` in one
  function body): that is a targeted query inside an unfinished
  declaration, a mechanism of its own, not a reason to interleave;
- a header boundary, where a semantic snapshot shared between
  translation units is taken;
- the end of the translation unit: everything left, then lowering.

The cursor is written with its first user, not before.  What it needs:
a finished declaration's nodes keep their indexes as the tree grows, and
the views' `SyntaxContext` caches the tree's arrays, so a flush during
the parse makes its own context; a declaration is whole when it returns
([class.mem]/6's deferred parts are parsed at the outermost class's
`}`); a declaration the parser kept as tokens is handed over as the
declaration-seq's range gives it (`syntax::Declaration(node)`), not
through `as<Declaration>()`, whose kind check makes it empty.

## Open questions

- The grammar views lack a few alternatives' parts (`return`'s operand,
  `noptr-declarator parameters-and-qualifiers`' noptr-declarator); sema2
  reads them in `syntax/syntax.h`, one named reader per production, until
  the views have them.
- Substitution failure, speculation and recovery after an error: their
  rules decide whether they are a third `Failure` or a context of their
  own ("Results of analysis").

### Builtins (#1526)

`tools/gen-builtin-registrations.py` writes `frontend/sema2-builtins.h`
from Clang's records: each builtin's id, spelling, signature, attributes
and C library function (`SEMA2_BUILTINS` names what sema2 implements and
the contract it was written for; a changed record fails the build).
`rules/expression/builtin-call.cpp` checks the custom ones and declares
the others on first use (`Context::builtin_function`), nonthrowing and
constexpr as their records say, so arguments convert as of any call;
`Evaluator::builtin_call` and lowering give each its operation.

Core: `__builtin_expect`, `alloca`, `addressof` (the built-in `&`) and
`constant_p` (`ExpressionKind::ConstantProbe`: no literal, its operand
kept for noexcept, templates and constexpr calls).  Memory and strings:
calls of the C library's functions.  Arithmetic: `popcountg`,
`mul_overflow` (the expansions `FunctionBuilder` shares with the old
front end), `labs`, `llabs`, `fabs`, `fabsf`, `fabsl`.

Not yet: constant evaluation of the memory, string, overflow, `labs` and
`fabs` builtins; `__builtin_constant_p` of a const variable it cannot
evaluate (clang folds some); `__int128`, enumeration and `bool`-result
forms of `popcountg` and `mul_overflow`; lowering `fabsl`, and
`__builtin_alloca` where a variable length array is in scope (the array's
end would give the block back, as GCC documents of its own).

Traits (`rules/expression/type-relations.cpp`): `__is_constructible`,
`__is_assignable` and their trivially and nothrow forms,
`__is_convertible`, `__is_nothrow_convertible`, `__is_base_of`,
`__is_layout_compatible` and `__is_pointer_interconvertible_base_of`.
The first three initialize or assign stand-in operands (declval) with the
ordinary rules, errors trapped.  A refusal stays one.  Not yet: what
those rules refuse (parenthesized
aggregate initialization, declared assignment operators), and the layout
compatibility of unions or classes with bases.
`__make_integer_seq` and `__type_pack_element` wait for variadic
templates.

A `long double` literal has its type only: its value is not in the model
(x87's 80 bits or binary128, the model's values being 64), so constant
evaluation, conversions, operators and lowering of one are refused.

Before the registry takes a SIMD family (#1526 BI5), from review of the
scalar one, whose guards stay until then:

- Signatures are parsed with their nesting: `_Vector<2, double>` is one
  parameter (`x86_row`'s splitting, or a shared parser).  1,763 of the
  1,801 pinned x86 vector signatures have a vector parameter and 456 more
  than three operands (up to six): a shared parameter pool with offset,
  count and immediate positions.  Tests: a five- and a six-operand row.
- A spelling is a range of variants across records (283 of 1,083 in
  `arm_neon.td`; `__builtin_neon_splat_lane_v` has 17): group by spelling,
  look it up, then resolve the variant by its type selector and target.
  Test: all 17 rows survive generation, in any table order.
- `BuiltinId` (uint8_t) becomes an operation id apart from a wider
  generated spelling index, with a generated lookup.
- The generator decodes types and flags from the selected record instead
  of repeating them in `SEMA2_BUILTINS`, which keeps the selection, the
  operation and the overrides; drift is caught by a checked-in snapshot or
  family invariants.  Test: `Fabs`'s spellings from one record.
- A generated checking kind (ordinary signature, address-of, constant
  probe, ...) and evaluation disposition (supported, unavailable, pending)
  beside the operation id, so that a rule is dispatched once for all the
  widths of a family.

### One authority per semantic question (reviews of #1501, 2026-12-20/21)

The reviews of #1501 found the same question answered in several places,
and work repeated.  Three invariants hold for new rules, each with a
check that does not depend on the machine's speed:

1. **Each expression is analysed once per semantic context.**  A rule
   that consumes an analysed child never goes back to its syntax for the
   same answer (a call's callee: the object and the member's lookup are
   kept and the callee is built from them).  Speculative analysis and a
   different evaluation context are explicit exceptions.  Checked by
   sema2-model's workloads (records against N; the chain workload bounds
   p->next()->self()... to linear).
2. **Each conversion is classified once and the result kept.**
   `ConversionRules::sequence` (over `classify` and `classify_pointer`)
   answers a `StandardConversion` (the operation, its rank from one
   table, the [over.ics.rank] tie-breakers).  Overload resolution ranks
   the sequences that hold it and returns the chosen function's;
   initialization applies them (`convert_argument`) without classifying
   again.  A lone viable function is not ranked: initialization
   classifies its arguments, once.  Casts use the same classification.
3. **Lowering consumes semantic decisions; it never rebuilds them from an
   expression's shape.**  A reference bound to a class prvalue is a
   `Materialize` node ([conv.rval]); a class assignment's value is the
   glvalue its `const X&` binds to.

Each question has one owner:

| Question | Owner | Done | Left |
|---|---|---|---|
| Lookup | `rules/basic/name-lookup`, `qualified-lookup`, `argument-dependent-lookup` | ADL as one rule (associated types, /3's suppression, the functions of Y not in X), the inline closure of its namespaces; a lookup answers `LookupEntry`s (introduction, target, the scope searched) | member lookup reads a class's scope directly; the inline namespace relation is found by scanning declarations (store it in the model before large headers; not measured) |
| Access | `rules/class/access` | every qualified lookup into a class, E1.E2, the member function selected; a using-declaration's own access; friends; the naming class through bases ([class.access.base]/4, /5: one primitive, the access a class grants at the place of use, applied along base paths); [class.protected]/1's object; conversions to a base judged when applied, not when ranked; special members of subobjects from the class's own context | qualified-ids name their own class, not the one named before `::` (nested-name-specifiers through a derived class) |
| Conversions | `rules/conversion` | standard conversion sequences classified once, ranked by overload resolution, applied by initialization; class arguments ranked (identity, direct reference binding) | reference binding is decided twice: `ConversionSequenceRules::reference` for ranking and `bind_reference` for a lone function or a declaration; one owner before user-defined conversions |
| Calls | `Expression::is_call()` | the consumers that need only the call (object initialization, constant evaluation) | switches still list Call, MemberCall and IndirectCall where they differ |
| Temporaries and copies | the model | `Materialize`; class assignment binds its parameter | temporaries of scalar type, destruction, copy elision's cases |
| Class properties | `rules/class/special-members` | one rule per subobject decides the implicit default constructor's deletion, a written constructor's required initializations and the implicit copy assignment's deletion or triviality, with clang's notes; the model's base walks are one (`Class::find_base`) | the answers are recomputed per use, not kept when the class is completed; memberwise assignment (a subobject's own `operator=`) is refused, not lowered |
| Call signatures | `Lowering::abi_signature` (`lower/objects.cpp`) | a function's definition and its calls take one `AbiSignature`: the result's passing, the object pointer, each parameter's, the VIR signature in that order | constructors, destructors, other calling conventions add to it, not to either path |
| ABI classification | `lower/objects.cpp`, `codegen::gen::classify_by_size` | an aggregate over 64 bytes is in memory by its size alone: no field is expanded (`struct S { char x[1000000]; }` passed by value: peak RSS 24.9 MiB before, 12.9 MiB after, as for 10 bytes) | a completed class's classification is not cached (each use classifies at most 64 bytes of fields) |

### Structure left from the review of #1504 (2026-12-21)

- **Context.**  Class layout (empty bases, bit-fields, ABI padding) is
  computed in `Context` next to language properties such as
  standard-layout.  Move layout behind an input independent of either
  analyzer (the Itanium placement the old analysis also computes), class
  record mutations behind a `ClassBuilder`, and friend visibility behind a
  declaration service; `Context` keeps the translation unit's state and
  hands out the services.  Splitting `context.cpp` into files alone would
  leave its interface as large.  (Done in #1504: creating a declaration
  apart from publishing it, friends listed per class, hidden declarations
  per scope.)
- **Calls.**  Ordinary calls, member calls, operators and constructors
  share `best_viable_function`; they should also share its result: the
  selected function with its conversion sequences, after which argument
  conversion and the checks that follow selection (access, deleted,
  consteval) are one function.  Candidate discovery and the expression
  made stay with each rule.

## Templates (TS0-TS10)

A template is analysed once, at its definition, into dependent sema nodes;
an instantiation transforms them ([temp.inst]), as clang's TreeTransform
does.  The old analysis analyses the syntax again under a binding and keeps
dependent expressions as written tokens; its rules for deduction, partial
ordering, specialization matching, argument checking and the order of
instantiation are proven against clang's tests and come across as
knowledge (each ported rule names the old file it came from), not as code.

**Dependent types.**  `TypeForm` gains `TemplateParameter` (depth, index,
pack), `DependentSpecialization` (template and argument list),
`DependentMember` (`typename Q::name`), `DependentDecltype` and
`PackExpansion`, interned as the compound types are, so that `==` stays one
compare.  A type knows whether it is dependent ([temp.dep.type]) from its
record, without a walk.

**Dependent expressions.**  A rule that meets a type-dependent or
value-dependent operand ([temp.dep.expr], [temp.dep.constexpr]) makes a
dependent node in place of a refusal: a template parameter's value, an
unresolved name (its lookup set at the definition, ADL left for the
instantiation, [temp.dep.candidate]), a dependent member access, call,
operator, cast or construction, `sizeof...`, a pack expansion, a fold.
Names that do not depend are bound at the definition ([temp.res]/10):
two-phase lookup is the model, not a pass.  The template keeps its
analysed pattern: a function's body, a class's members.

**Rebuild entries.**  Substitution makes each node again through the rule
that made it, with substituted operands: a rule is a syntax reader over an
operation on model values (`binary_operator(op, Expression, Expression)`,
a call of a candidate set with arguments, a member access, an
initialization).  Rules that read and decide in one function are split
first, with no change in behaviour (TS3).

**Arguments and specializations.**  An argument list is interned (type,
value, template or pack; packs interned so that equal slices are one
index).  A specialization is a record keyed by its template and list: the
declaration made, the pattern chosen (primary, partial or explicit), the
deduced arguments of a partial specialization, and its state (declared,
pending, defining, defined, failed).

**Substitution failure** ([temp.deduct]/8).  `Failure::SubstitutionFailure`
is a third failure, and substitution in a deduction runs in a speculative
context entered through a guard: no diagnostic is reported (the first is
kept as the candidate's note), declarations made under it are not
published, and a specialization it started is marked failed, not left
half-made.  A hard error inside an instantiated definition is not a
substitution failure ([temp.deduct]/8, "immediate context").

**Order** (the old analysis's, which is clang's): a declaration is
instantiated at its use; a definition is queued for the end of the
translation unit ([temp.point]/7), except a constexpr function and a class
that must be complete; member function bodies are instantiated when used;
nesting is limited to 1024 ([temp.inst]/16); an instantiation wanted only
by a member never used reports nothing.

**Lowering and mangling.**  An instantiated function is a `Function` with a
body, lowered from the used-inline worklist (a COMDAT, as an inline
function).  The mangler adds template-args (`I...E`), template parameters
(`T_`), literals (`L...E`), the return type of a function template's
encoding and the dependent forms of a signature ([abi:mangling-template]).

**Non-type arguments** take today's constants (integral, enumeration,
bool, null pointer, the address of an object or function).  Class-type
arguments wait for the constant evaluator's redesign: one evaluator over
sema nodes, its values kept by the analysis and read by lowering.

Steps:
- **TS0** (done): this section.
- **TS1** (done): dependent types and expressions; a type parameter names a type;
  template bodies analyse into dependent nodes and are kept.
- **TS2** (done): template-ids as types and expressions ([temp.names]), argument
  checking and conversion ([temp.arg]), default arguments, the
  argument-list and specialization tables.
- **TS3** (done): rebuild entries (no change in behaviour).
- **TS4** (done): substitution; class templates instantiated; lazy member
  bodies; the queue; lowering of instances.
- **TS5** (done): function templates: deduction ([temp.deduct.call],
  [temp.deduct.type]), substitution failure, candidates in overload
  resolution, explicit arguments.
- **TS6** (done): mangling of specializations and function template
  signatures, value-dependent arguments in them (`X <expression> E`); a
  signature of an expression the mangler has no production for is
  refused where the template is declared.
- **TS7**: variadic templates, `sizeof...`, folds.
- **TS8**: partial specializations and partial ordering; explicit
  specializations and instantiations (these two done: one matcher for
  both, [temp.expl.spec]/14's properties, [temp.explicit]/4).  Class
  template partial specializations of type and non-type parameters done
  (`rules/template/partial-specialization.cpp`: matching, deducibility,
  the most specialized of two by [temp.class.order]); left: packs,
  template template-parameters, ordering of non-type arguments, and the
  point of use: `TemplateRules::complete` has no location of the use, so
  an ambiguity is reported at the primary template, not where clang does
  ([temp.point]).  Function templates overloaded and redeclared done
  ([temp.over.link]/7 in `rules/template/equivalence.cpp`: types by
  identity, dependent expressions node by node, a form not compared yet
  refused), with [over.match.best]/2.4-/2.5 and [temp.func.order] (types
  of a call's arguments, /9's references); left: packs in ordering,
  non-deduced contexts, and expressions of forms the comparison lacks.
- Function default arguments ([dcl.fct.default]): done for functions,
  members (analysed when the class is complete), constructors and templates
  (substituted where used); left: naming an earlier parameter (refused),
  ones added by a redeclared function template.
- Variadic templates ([temp.variadic]), in part: template-ids of class
  templates with a trailing type or integral pack, `T...` of a pack's name
  in a type argument list, and their mangling.  Left: function parameter
  packs, other expansion patterns, `sizeof...`, non-type pack
  declarators (`int... N`), partial specializations and function templates
  with packs.
- **TS9** (in part: member templates and member class templates of
  class templates done; alias templates, dependent bases, static data
  members of class templates, `typename` and dependent qualified-ids
  done; static member function templates done; member functions, constructors and
  destructors of a class template defined outside it done; variable templates done:
  a hidden pattern variable, specializations made at a non-dependent
  template-id, a `VariableTemplateId` expression for a dependent one;
  `static_assert` and type traits that depend on a parameter wait for the
  instantiation): member templates, out-of-class members of templates,
  partial specializations of variable templates, friend templates,
  `template`.
- **TS10** (in part): constraints and concepts (`rules/template/
  constraints.cpp`).  Done: concept definitions (a concept is a template
  whose pattern is a bool variable, [temp.concept]/4's no associated
  constraints, an atomic constraint of a non-dependent type other than
  bool rejected at the definition as clang does), concept-ids
  ([temp.names]/8), type-constraints ([temp.param]/4, qualified ones too),
  requires-clauses and trailing ones joined into one associated
  constraint ([temp.constr.decl]/3), satisfaction by && and || and
  substituted atoms, a substitution failure being "not satisfied"
  ([temp.constr.atomic]/3: `Diagnostics::Trap`), checked at deduction
  ([temp.deduct]/5) and for a class or variable template-id
  ([temp.names]/7), redeclarations compared by their constraints
  ([temp.over.link]/6), and clang's mangling of them (`Tk`, `Q`, `sr`,
  `st`, `u`; the symbols of `cxx/run/sema2-concepts` are clang's).
  Requires-expressions ([expr.prim.req], `rules/expression/
  requires-expression.cpp`): simple, type, compound (noexcept and a
  return-type-requirement on `decltype((E))`) and nested requirements,
  local parameters, a non-dependent one decided where it is written, a
  dependent one a `Requires` node decided at substitution, a failure
  under the trap making it false ([expr.prim.req]/6); a parameter
  substituted to an array or function type is adjusted ([dcl.fct]/5),
  in a function template too (`cxx/run/sema2-requires`).  Left: clang's
  mangling of a requires-expression (`rq`), an operator of a class
  operand at substitution, ordering by constraints ([temp.constr.order]:
  two candidates equal but for their constraints are ambiguous), a
  type-constraint of a pack or in a parameter-type-list, a trailing
  requires-clause naming a function parameter, clang's notes on why a
  constraint is not satisfied.
- Later: deduction guides, class-type non-type arguments, the
  definition-time diagnostics clang gives.

## Steps

- **S2-0** (done): `-fsema2`, the driver entry, `Diagnostics` (refusals),
  `[basic.link]/1` the translation unit, `[dcl.pre]/7` the
  empty-declaration.
- **S2-1** (done): `int main() { return 0; }`, every alternative of each
  production it passes through a named stub.  Model (`model/`, one class a
  header, handles on `storage/`): `Handle`, `Type` (fundamental types),
  `Expression`, `Statement`, `Declaration` and `Function : Declaration`
  (a `Method : Function` later).  Context: `Context` (diagnostics, the
  lexer's answers, the model's constructors, `Analysed<T>`), the RAII
  `FunctionScope`.  Rules, a class per clause: `DeclarationRules`
  ([dcl.pre], [dcl.fct.def.general], [dcl.spec], [dcl.type.simple],
  [dcl.decl], [dcl.fct]), `MainFunction` ([basic.start.main]),
  `StatementRules` ([stmt.pre], [stmt.block], [stmt.jump], [stmt.return]),
  `ExpressionRules` ([expr.pre], [expr.prim.literal], [lex.icon]),
  `InitializationRules` ([dcl.init]/17 copy-initialization).  Tests:
  `src/test/diag/sema2-*.cpp`; `vtest --check cxx-layering` fails a sema2
  file that includes the old analysis.
- **S2-1b** (done): `[dcl.pre]` simple-declarations at namespace scope:
  `int` variables with no initializer or `= expression`
  ([dcl.init]/15-17), several init-declarators ([dcl.decl]/3), function
  declarations before a definition; the global namespace as a `Scope`
  with redeclaration rules ([basic.scope.declarative]/4, [basic.def.odr]/1,
  [over.load]/2 on the return type, [basic.start.main]/3 a variable
  `main`).  `vtest sema2`: 4 agree, [dcl.pre] refusals 5766 -> 2607
  (what is left is static_assert-declarations); runs first refused at
  [class.pre] now that a class declaration is refused as such.
- **S2-2** (done): compiled and run.  `lower/`: function bodies built as
  VIR with `codegen/gen.h`, [basic.start.main]/5 (flowing off main's end
  returns 0), [stmt.return]/2 (another function's end traps); symbols by
  `Mangler` on the shared Itanium writer ([abi:mangling-structure],
  [abi:mangle.name], [abi:mangle.function-type]); symbols and data through
  `BackEnd`.  Symbols equal clang++'s (`cxx-run` `sema2-*`, -O0 to -O3).
- **S2-A** (done, #1489): the architecture strengthened before more
  language: `-fcxx-sema2-statistics` and `vtest sema2-model` as the
  baseline ("Measurements"); typed indexes that cannot be compared or
  advanced past their table; compact stored types and records, a
  declaration's kind and payload made together; constant-time sizes of
  the model's ranges; overload resolution as one operation that rejects
  ambiguous exact matches; lookup results as typed ranges over a name
  index (declarations, references and functions flat in N); results
  that say why they failed, `[[nodiscard]]`; `Restore` for scoped state;
  `SourceReader` and `Diagnostics` apart from `Context`; the layers
  checked.  Each part has its section above; doc/STYLE-sema.md is the
  style a sema2 change follows.
- **S2-P** (done): sema2's entry is `Analysis`, made after the parse;
  analysing a declaration at a time during the parse measured 8.6% slower
  and rejected ("With the parser").  Left: the cursor and its flushes,
  with their first user.
- **T1-T16** (in progress): types and declarators ([basic.types],
  [basic.compound], [dcl.meaning], [dcl.fct]), one commit each.
  - **T1** (done): compound types interned per storage, pointers first
    ("Types"); `PointerType`; the mangler refuses a compound type until
    T14.  No declarator makes one yet: the model's tests do
    (`sema2-model-test`: identity, projection, another storage's class,
    3000 levels made twice).
  - **T2** (done): cv-qualifiers in `StoredType` ("Types"); const and
    volatile in a decl-specifier-seq, through typedef-names too;
    [dcl.init]/7 (no default-initialized const object), [basic.link]/3.2
    (a namespace-scope const variable has internal linkage), [conv.lval]/1
    and [expr.type]/2 (the prvalue drops cv), `main` returning int itself;
    the categories of [basic.fundamental].  Refused until their rule: a
    cv-qualified parameter type (T8 keeps it apart from the function's
    type, [dcl.fct]/5), a cv-qualified data member ([class.default.ctor]),
    a default-initialized const object of class type.
  - **T3** (done): declarators composed through the grammar views
    ([dcl.meaning]/4): `declarator(written, T)` walks from the outside in,
    `* cv D1` making D1's type "cv pointer to T" ([dcl.ptr]/1), `( D1 )`
    D1's ([dcl.meaning]/6), `D1 ( ... )` a function returning T; a
    `DeclaratorMeaning` carries the composed type (a function's return
    type).  Variables, typedef-names, data members, parameters and
    function returns take pointer types; lowering refuses them (no
    pointer is lowered or mangled until T14, T15).  Two shapes of the
    parse are read by name in `syntax/syntax.h`: a parenthesized D1 with
    a suffix stays in the suffixed node (`( D1 ) ( ... )`), and one
    cv-qualifier of a ptr-operator is its token while two are a
    cv-qualifier-seq node.
  - **T4** (done): a ptr-operator's qualifiers read in full
    (`ptr_operator_qualifiers`): const and volatile at any level and in
    any order, once or repeated (clang warns of a repeat); any other
    qualifier the parse takes there is refused (`__restrict` is part of
    the type in clang, `_Nonnull` and the rest are not; T3 dropped them
    silently, so `int *__restrict p; extern int *p;` was accepted).
    Pointers to incomplete classes and to cv void.  What else makes a
    pointer declarator ill-formed needs a later step: a pointer to a
    reference ([dcl.ptr]/4, [dcl.ref]/5) with T5.
  - **T5** (done): lvalue and rvalue references, interned as compound
    types of their own kinds (distinct, [dcl.ref]/2), collapsed in
    `Type::reference_to` ([dcl.ref]/6), a typedef's reference keeping no
    cv ([dcl.ref]/1); no pointer to a reference, no reference to void, an
    initializer unless extern ([dcl.ref]/5); direct binding to an lvalue
    of a reference-compatible type ([dcl.init.ref]/5.1), the ill-formed
    5.2 and 5.4.4; an id-expression naming a reference is an lvalue of
    the referred type, a call returning one an lvalue or xvalue
    ([expr.type]/1, [expr.call]/14).  Refused: binding to a temporary
    (5.3, 5.4), a call of a function with a reference parameter
    ([over.ics.ref]), reference members ([class.default.ctor]),
    constexpr references, `int &(&r)` (clang accepts, GCC and
    [dcl.ref]/5 reject), and in lowering every read through a
    reference (lowered since T15).
  - **T6** (done): arrays of N and of unknown bound, interned with
    their bound (`CompoundTypeRecord` 16 bytes); suffixes composed from
    the last ([dcl.array]/3); a bound a constant expression of type int
    greater than zero (`InitializationRules::constant_value`); an array's
    cv on its elements ([basic.type.qualifier]/3, `Context::qualified`);
    arrays of references, void, functions, unknown bound and functions
    returning arrays ill-formed; [basic.link]/11's major bound, a later
    bound completing the variable's type; [dcl.init]/17.5.  Refused: a
    zero bound and flexible array members ([ext:gnu_zero_length_array]),
    variable length arrays ([ext:clang_vla]), array-to-pointer
    conversion, references to arrays, array parameters (T8), attributes
    after a declarator-id (before T6 dropped silently: a GNU vector
    typedef was its element type).
  - **T7** (done): abstract declarators ([dcl.name]) composed like
    declarators, through the same `ptr_operator` and `array_suffixes`:
    unnamed parameters of pointer, reference and array types; type-ids
    elsewhere (casts, sizeof, template arguments) wait for the rules
    that read them; an abstract function declarator waits for T8/T9.
  - **T8a** (done): [dcl.fct]/5's adjustments: an array parameter is
    a pointer to its element; a parameter's top-level cv stays on it
    (the body reads a const parameter) but is not part of the
    function's parameter-type-list, which redeclaration, overload and
    overload resolution compare unqualified.  The mangling reads the
    parameter's own type: fundamental types mangle without cv, so it
    makes no difference until T14 mangles pointers (`int *const` is
    `Pi`).
  - **T8b** (done): function types, interned: a Function or
    VariadicFunction record (its return type, the first link of its
    parameter-type-list) and one ParameterTypeLink record per
    parameter, its type and the next link, so equal lists and equal
    tails intern once and need no interner of their own.  A parameter
    declared as a function (`int g(int)`, abstract `int (int)`) has
    the function type, its parameters' cv deleted ([dcl.fct]/5), and
    is adjusted to a pointer to it (its test came with T9).
  - **T9** (done): a function declarator around another declarator,
    named or abstract ([dcl.fct]/1): D1's type is the function type,
    so `int (*p)(int)`, arrays of and functions returning pointers to
    functions compose as before; functions returning functions and
    arrays of functions are ill-formed ([dcl.fct]/11, [dcl.array]/1)
    however they are composed.  Refused: initializing one from a null
    pointer constant (T12) or a function's name (T13), calls through
    one ([expr.call]), binding a reference to a function.
  - **T10** (done): typedef-names of any compound type, and
    alias-declarations at namespace and block scope ([dcl.typedef]/2:
    the same semantics).  A typedef-name of a function type
    ([dcl.fct]/12) declares functions (`F f;` is `int f(int)`), its
    parameters unnamed; cv on a function type is ignored ([dcl.fct]/9,
    clang's warning not given).  Refused: attributes on an
    alias-declaration, defining a function through a typedef-name.
  - **T11** (done): redeclarations and overloads across the compound
    types, checked against clang: pointers, references, arrays and
    function pointers as parameters (the adjusted type decides), as
    variables of another type ([basic.link]/11).  One rule was
    missing: [dcl.array]/3, an array declared without its bound after
    one with it takes that bound, so `extern int h[3]; int h[];`
    defines `int h[3]`.
  - **T12** (done): pointers copy-initialized by standard conversions:
    the null pointer conversion ([conv.ptr]/1: an integer literal of
    value zero, or `nullptr`, now a prvalue of std::nullptr_t), the
    qualification conversion of pointers ([conv.qual]/3: cv added
    below the top, every level above const) and to a pointer to cv
    void ([conv.ptr]/2); a Conversion expression records which.  Any
    other source of a pointer without a class or function involved is
    ill-formed.  Refused: arrays below a pointer, pointers to classes
    ([conv.ptr]/3), conversions to bool and other non-pointer types,
    calls that need a conversion (overload ranking), literals other
    than int (`0L`), decltype(nullptr), lowering a conversion.
  - **T13** (done): unary `&` (an lvalue's address, [expr.unary.op]/3)
    and `*` (an lvalue of the pointee, /1; void and non-pointers
    ill-formed), as AddressOf and Indirection expressions; the name of
    one function as an lvalue of its function type; array-to-pointer
    and function-to-pointer conversions ([conv.array], [conv.func])
    before the pointer conversions of T12 and as `*`'s operand.
    Refused: the address of an overload set ([over.over]), address
    constants ([expr.const]), qualification conversions with arrays at
    one level of both, operators on class operands, array arguments in
    calls, lowering any of it.
  - **T14** (done): Itanium mangling of the compound types
    ([abi:mangling-type]): P, R, O, arrays (A n _, A _), function
    types (F ... E, v, z), cv-qualifiers (V K) and their
    substitutions: every type but a builtin is a candidate, written
    parts first.  A parameter's top-level cv is not mangled.
    Functions with compound parameters are now emitted (their bodies
    may not read such a parameter yet, T15); the 19 symbols of
    cxx/run sema2-mangle-compound are clang's.
  - **T15** (done): pointers and references lowered.  An object is
    held in a scalar: int in I32, a pointer and a reference (its
    object's address) in Ptr; locals, parameters, results, calls and
    static locals take either.  A glvalue lowers to its address (a
    variable's slot or symbol, a reference's stored address, `*`'s
    operand, a reference-returning call); a prvalue to its value (a
    load, `&`, the null pointer, array-to-pointer and
    function-to-pointer as addresses, qualification as the operand).
    Global pointers of null value are defined (.bss).  Refused: a
    namespace-scope pointer or reference initialized with an address
    (an address constant needs a relocation), objects of other types
    (arrays, classes, other arithmetic types).
  - **T16** (done): review of T1-T15, by a reviewer reading the
    branch's diff without running it, and the PR's own review.  Fixed,
    each in its own commit with a test that fails without it: an
    rvalue reference to function bound to a function lvalue
    ([dcl.init.ref]/5.3.1) was rejected; a discarded `*g();` dropped
    the call; volatile objects were read and written as plain ones and
    a discarded volatile glvalue not read ([expr.context]/2); a
    constexpr object was not const ([dcl.constexpr]/10), so an extern
    const redeclared constexpr was rejected; a const integral variable
    was not usable in constant expressions ([expr.const]/4); the
    address of a constexpr variable was refused with another rule's
    message.  Checked and found to hold: an array argument to an
    overloaded function (refused at [conv.array] before overload
    resolution), cv through a typedef-name of a reference type
    (dropped, [dcl.ref]/1).  CodeRabbit skipped the PR (over 100
    files).
  - T8 function types
    and [dcl.fct]/5's adjustments; T9 function pointers; T10 typedefs and
    alias declarations; T11 redeclarations and overloads across compound
    types; T12 pointer initialization, `nullptr`, qualification
    conversions; T13 `&`, `*`, array-to-pointer; T14 Itanium mangling of
    compound types; T15 lowering; T16 review.
- then the rest of `[stmt]`, the architectural prototype, then types;
  variables, aliases, enumerations; lookup and namespaces; expressions and
  conversions; initialization; functions and calls; overload resolution;
  classes; special members; constant evaluation; templates; constraints;
  the rest; the old analysis deleted.

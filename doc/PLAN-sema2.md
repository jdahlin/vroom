# PLAN-sema2: the C++ semantic rules rewritten, behind -fsema2

Status (2026-12-24): sema2 compiles most C++20.  All 3,663 C++20 programs of
`src/test/cxx/run` compile with it and run correctly at `-O0` and `-O2`, and it
built all of V8 (2,079 C++ files; `packages/` port `v8`, feature `sema2`).  Of
clang's 1,017 C++20 test runs 677 agree with clang, 313 stop at something sema2
refuses and 27 at a parse error; none is wrong.  It is not the default: what is
missing for that is in [PLAN-sema2-migration.md](PLAN-sema2-migration.md),
"Switching".  This document is the design; how it was built, step by step, is in
the git history of this file (steps S2-0 to S2-P, T1-T27, TS0-TS10).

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

sema2's measure is `vtest sema2`: the C++20 runs (1,017 on 2026-12-24) (last `-std=` is c++20, gnu++20 or c++2a, as `cxx-sema --by-std` counts them) of cxx-sema's
tests (clang/test/CXX, SemaCXX, SemaTemplate, src/test/cxx/sema), judged
against clang's recorded error lines (`src/test/cxx/sema/clang-oracle.tsv`,
no clang runs): agree, not yet (a refusal), not parsed (the parser's or
preprocessor's errors stop sema2), wrong and crash (always failures).
`src/test/cxx/sema2/clang-cxx20.tsv` is the ratchet: an agreeing run must go
on agreeing, a new one is blessed in the commit that made it.  The summary
tallies refusals by subclause in the tests' own files: what to write next.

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

On 2026-12-20 every workload (declarations, functions, references, nested
blocks, call arity, overloads; N = 500, 2000, 8000) became flat in N:
instructions, records and bytes per N do not grow.

Reproduce: `cmake --build --preset vcc && build/linux/src/vtest
sema2-model [-k WORKLOAD]`; one file: `v++ -std=c++20 -fsyntax-only
-fsema2 -fcxx-sema2-statistics F.cpp`.  The generated sources stay in
`build/vtest-sema2-model/`.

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

- **State of the use inherited by a definition made on demand.**  `Context` has
  dozens of ambient members (`within`, `nesting`, `comparing`, ...).  An
  instantiation started from inside a discarded statement or a defaulted
  comparison runs with them set, so its own uses are not recorded and their
  definitions never emitted: valid programs do not link (TODO.md,
  "Review of 2026-12-24").  One guard that every on-demand definition enters
  would remove the class of bug.
- **Debug information** has no design here: with `-g`, sema2's lowering gives a
  function and one line row.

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

Not yet, as of #1526: constant evaluation of the memory, string, overflow, `labs` and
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

## Templates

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

**Non-type arguments** take every structural type, class types included.

**Left**: an explicit specialization written inside a class template; some dependent
expressions in a signature that the mangler has no production for; the notes that
say why a constraint is not satisfied.  The full list of refusals comes from
`vtest sema2` and `vtest sema2-programs`.

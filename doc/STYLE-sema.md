# Style for semantic analysis

Use this guide when writing or reviewing
[sema2](../src/frontend/cplusplus/sema2/). [STYLE.md](STYLE.md) covers
names, formatting, language features and library policy. The
[sema2 plan](PLAN-sema2.md) records implementation status and measurements.
This guide describes what new code should do. Some existing code still
needs to catch up.

The first section is specific to C++ analysis. The remaining sections use
sema2 examples for design choices that other modules can adopt independently.
When another module needs the same rule, move the common guidance to
[STYLE.md](STYLE.md) and keep the semantic examples here.

## Write the rule in the language of the standard

A reviewer with the grammar and the relevant paragraphs open should be
able to follow the decisions in order. Start a nontrivial change by
tracing an accepted example, a rejected example and a boundary case.
Identify when each name becomes visible, which facts are deferred, which
changes survive failure and where the first diagnostic belongs.

- Put the rule in `rules/CLAUSE/`, one file per subclause. Name operations
  after the standard's questions. Cite n4861 as `[label]/paragraph` beside
  the decision it justifies. Paraphrase the reasoning. Keep extensions
  (`[ext:NAME]`), implementation choices and ABI requirements distinct.
- Read grammar views. Use `visit` with `Overloaded` for alternatives and
  refuse unhandled forms at the relevant syntax. Give a missing production
  part a named reader in `syntax/`. Keep child offsets, punctuation searches
  and token decoding out of semantic decisions: `rules/` reads no child by
  its position and no node's raw `elements()`; a list is a named reader of
  its items, a child a named reader of it (`vtest --check syntax-audit`,
  check `vcc-sema2-raw-syntax`, no baseline).
- Consume a node's heterogeneous children in `syntax/` as soon as the
  production is known: a reader returns typed views, a `Location` for a
  diagnostic, or the semantic value, never a bare `SyntaxElement` that its
  caller must classify again. Work deferred to later (a member function's
  body, a default member initializer: complete-class contexts) keeps the
  grammar's view (`syntax::FunctionBody`, `syntax::BraceOrEqualInitializer`)
  so the consumer does not rebuild it. Use the existing grammar views
  first; introduce a constrained choice only for a token/node alternative
  that recurs.
- Use `Name` for identity and `Location` for where something was written.
  Keep both when a later diagnostic needs the original declaration.
- Keep sema2 independent of legacy analysis. A proven corner case belongs
  in a regression test. Implement its rule against the new model.
  Unsupported cases get an explicit refusal with the subclause.

### Example — choosing a function

For `int f(int);`, `int f(int, ...);` and the call `f(1)`, both candidates
accept the argument without using an ellipsis conversion. Neither wins.
Reversing the declarations must leave the call ambiguous. Repeating the
same declaration twice must still yield one candidate.

The [call rule](../src/frontend/cplusplus/sema2/rules/expression/function-call.cpp)
controls the order. Lookup supplies declarations, the rule checks which
can participate, [overload resolution](../src/frontend/cplusplus/sema2/rules/overload/overload-resolution.cpp)
chooses a unique best viable function, and initialization converts the
arguments for that function. See `[over.call.func]/3`, `[over.match.best]/3`
and `[expr.call]/7`. If ranking needs an unimplemented conversion, refuse
that case. Picking the last candidate would make source order decide meaning.

## Give each decision an owner

| Question | Where it belongs in sema2 |
| --- | --- |
| What did the parser recognize? | Grammar views and `syntax/` |
| What is permitted and in what order? | The clause in `rules/` |
| What is already known about this entity? | A query on a `model/` handle |
| What changes in this translation unit? | A named operation in `context/` |
| Where are records kept and how are they found? | Tables, indexes and model accessors in `storage/` |
| How does the established meaning become symbols and VIR? | `lower/`, consuming the model |

**Semantic analysis owns language decisions.** The semantic model records
their results. Constant evaluation and lowering consume those results.
Neither independently repeats overload resolution, name recognition,
access checking or conversion validation. So:

- A function called without being written (a constructor, destructor,
  `operator delete`, conversion) is chosen by a rule, which also checks
  that it is accessible and not deleted. The model holds the choice, with
  its default arguments, and the evaluator and the lowering read it.
- A function or namespace that means something by its name is recognized
  once, when it is declared. Its handle answers by an enumerator, such as
  a `BuiltinId`. A spelling is read again only to be written out: a
  symbol, a section, an assembly text.
- When a consumer needs a fact the model lacks, add it to the model where
  the rule decides it. Sharing the selecting function is not enough: the
  second caller selects again, and drops the checks around the first.
- What only exists in a consumer stays there: the final overrider of an
  object's dynamic type during evaluation, how the ABI passes a value,
  which instruction to use.

Keep state that lasts for one operation on that operation. For example,
`OverloadResolution` owns the candidates of one call. A recursive call must
be able to start another resolution without saving the outer candidates.
Introduce a helper with its first real consumer. Use a shared algorithm
when the steps and failure behavior agree. Similar spelling alone is a
poor reason to combine two rules.

Before implementing a semantic operation, identify its existing owner.
Extend that owner or extract the shared algorithm when the steps and
failure behavior agree. A new language construct that needs the same
semantic decision should reuse it. Keep distinct language rules and
diagnostics with their callers.

**Keep optional lookups flat.** When each step depends on the preceding
result and every miss has the same outcome, use guard clauses. When the
chain answers a semantic question, name that question on the owning
handle and return an Optional. Keep the caller responsible for what to do
on a miss. Avoid nested positive checks and long boolean expressions that
hide the sequence.

Before adding a method to `Context`, identify the object or operation
that owns the decision. `Context` declares and publishes entities and
knows where analysis is. Queries and mutations of an entity belong on the
entity's handle: a mutation is a `const` method taking `Context&`
explicitly, declared in `model/` (which forward-declares `Context`) and
defined in `context/`, where it checks that the handle's storage is the
context's. For example, `declared.mark_inline(context)` and
`f.define(context, body, parameters, scope)` on `Function`
(`context/function.cpp`), `c.record_layout(context, laid_out)` on `Class`
and `member.place(context, offset)` on `DataMember` (`context/class.cpp`).

An entity reaches its record through two private accessors:
- `record()` reads it (defined in `storage/model.cpp`, where the
  queries are, or, with the short accessors a unit calls most, in
  `storage/model-inline.h`);
- `mutable_record(context)` changes it in place (defined in the
  entity's `context/` file), through the context's private
  `get_record` overloads, whose `get_declaration` checks that the
  handle's storage is the context's.

Both have a deduced return type, so no `model/` header names a storage
record. Acquire a record where it is written and do not hold the
reference across anything that may grow a table (declaring, appending to
a list): compute first, then acquire, as
`Function::set_member_initializers` does. Copy a record out and save it
back only where construction is staged or publication deferred. An
operation that keeps several records in step (a function's virtual slot
and its class's slot count) writes them together, in one mutation. No
`const_cast`, and no raw storage access outside `context/` and
`storage/`.

A separate operation class is justified only by state, a lifetime or an
algorithm of its own:
- `Specializations` (`context/specializations.h`) keeps the index and
  the lifecycle of specializations across entities, over
  `SpecializationKeys` in `storage/`;
- `ClassLayout` (`context/class-layout.h`) places one class's
  subobjects; each placement depends on everything placed before it
  (the data size so far, the empty subobjects at each offset), state it
  holds while it runs;
- `Substitution` holds one instantiation's bindings;
- `OverloadResolution` holds one call's candidates.

Whether something is allowed stays in the clause's rule; the entity or
operation only records it, and keeps the records that depend on it in
step. The
[layering check](../src/bin/vtest/check-layering.cpp) holds each owned
field to its owner's file; a new owner adds its fields there.

Only `sema2.cpp` coordinates analysis and lowering. A lowerer that needs
to repeat lookup or inspect the original declarator is a sign that the
model is missing a fact. The [layering check](../src/bin/vtest/check-layering.cpp)
checks direct includes. Reviewers also check what a file reaches through
those headers.

## Make the result say what happened

| Meaning | Return or action |
| --- | --- |
| A value can legitimately be absent | `Optional<T>` |
| A rule produces a value or fails | `Analysed<T>` |
| A check succeeds or fails | `Checked`, with `done` on success |
| The program violates a rule | `context.ill_formed(...)` at the offending syntax |
| The implementation cannot decide yet | `context.not_yet(...)` with the missing rule |
| An internal invariant was broken | The project's checked failure path, such as `VCHECK` or `VBUG` |

Report a failure once, at the point that knows why. Preserve the reason
when returning through a different result type.

```cpp
auto best = resolution.best_viable_function();
if (!best)
    return best.failure();
```

Mark fallible results `[[nodiscard]]`. At a boundary that deliberately
continues after diagnostics, make the discard explicit and say what can
still be analysed. For example, a declaration can check the remaining
declarators while preserving its first failure. Never infer success by
comparing diagnostic counts. A dependent value, a missing initializer
and a known zero are three different facts.

A speculative operation needs a stated policy for diagnostics and
mutations before it can reuse an ordinary rule. List what it commits,
what it rolls back and which failures must escape. Keep unsupported
semantics visible even when trying another alternative.

Write a message as one pattern whose `{}` holes take typed arguments:
`context.ill_formed(op, "expr.compound", "invalid operands to binary
expression ('{}' and '{}')", left.type(), right.type())`. The arguments
are a `Type`, a `Name`, text, an integer, `ModelInteger` (a value of the
model with its signedness), `GroupedInteger` and `FloatingValue`
(`context/diagnostics.h`); the text is formatted into a stack buffer,
never allocated. Build a message with `context.format` only when part of
it is conditional, and never by chains of `append`.

### Recovery after a failed part

A rule analyses independent parts unconditionally and asks once:

```cpp
auto left = operand_of_target(parts.left);
auto right = operand_of_target(parts.right);
if (auto poison = poisoned(left, right))
    return *poison;
```

| Parts | Pattern |
|---|---|
| Independent, fixed number | `poisoned(a, b, ...)` |
| Independent sequence | a `Failures` accumulator |
| One needed by the next | return its failure at once |
| A declaration later lookup needs | a refused binding |

This is sound only because every entry point into syntax
(`operand_of_target`, `InitializationRules::clause`,
`DeclarationRules::type_id`) returns at once when a `Trap` already holds a
failure (`Diagnostics::doomed`).  A new entry point asks the same, and an
operation checks for poison before it reads a value.  A rule does not test
for a trap to decide whether to analyse a part.

## Keep state local and lifetimes explicit

Use a named guard for a semantic transition such as entering a function.
Use `Restore<T>` for the individual values it saves. Save before mutating.
Test nested entry and an early return from the inner operation.

C++ destructors run on ordinary returns. A `longjmp` that bypasses a
nontrivial automatic destructor has undefined behavior. In a negative
test, construct owning fixtures **before** the function that establishes
the jump target. Pass references to the failing operation. Check that the
expected failure occurred and let the owner be destroyed normally.
Run leak detection when changing this boundary.

## Separate identity from representation

- Rules take bound handles such as `Expression` and `Type`. Persistent
  records store typed indexes or compact values such as `StoredType`.
  Rebind through the owning storage when answering a query.
- Include the owner in equality whenever a value contains a local index.
  The first class in two independent stores can have the same slot.
  Test that they compare unequal, that binding the same class twice
  compares equal, and that fundamental types remain owner-independent.
- Keep raw positions and sentinel encodings private to storage. A table
  accepts only its own index. Use `after` within a checked contiguous run.
  Ask the model about declaration order, for example with `members_after`.
- Use `enum class` for alternatives, predicates for questions and flags
  for independent properties. Couple a kind with its payload at construction.
  Check the kind before reading a union member. Exercise wrong-kind access
  and round-trip the largest supported payload.
- Keep records that move with `realloc` trivially copyable and destructible.
  Put representation contracts in [invariants.cpp](../src/frontend/cplusplus/sema2/storage/invariants.cpp).
  Assert intentional contracts such as a four-byte nullable index. Measure
  ordinary record sizes so a layout change can be reviewed on its merits.

## Make traversal costs visible

Use range-for for one sequence. Keep an index when pairing arguments with
parameters or when the position itself has meaning. Expose `size()` when
the count is already known. Avoid hiding a walk behind a cheap-looking
query. A table can move during a recursive call or an append. Carry an
index across that operation and reacquire the record afterwards.

Choose the search domain before writing the loop. Unqualified lookup
stops at the first matching scope in the supported subset. A redeclaration
check confined to the current scope must stay there. For overloads, walk
all declarations of that name in declaration order. Scanning every member
for each fresh name costs N(N−1)/2 visits for N distinct names, even if a
hash table exists elsewhere.

A question about a class that asks the classes of its members and bases goes
into each class once, not once per member: `struct Ti { Tprev a, b; };` doubles
the work at every level otherwise.  Record the answer in the class when it is
stable at completion (`is_empty`, `is_structural`); where it is not, as with an
exception specification that may not be instantiated yet, keep an `IndexSet`
(`model/index-set.h`) of the classes met and record nothing.  A walk over base
classes enters a virtual base once.  `vtest sema2-growth` holds each program shape
to linear or quadratic growth: add the shape a new question walks.

## Use modern C++ where it enforces a contract

Prefer defaulted equality when all fields participate, designated
initializers for records, and concepts or `requires` expressions to check
which operations should compile. Test a forbidden operation as well as a
permitted one.

### Constant evaluation

Prefer `constexpr` for value constructors, comparisons, predicates and
transformations that make sense on constant inputs. Follow the whole
call chain, including checked access. A successful `Optional<T>::value()`
must be able to check presence at compile time. Keep the same failure
path at runtime. Calling `VBUG` on an invalid path also prevents that
path from becoming a constant expression.

Test the property a caller relies on with `static_assert`. For example,
qualification changes identity and preserves the underlying category.

```cpp
constexpr Type integer = Type::fundamental(FundamentalType::Int);
constexpr Type qualified = integer.qualified({.const_ = true});
static_assert(qualified != integer && qualified.is_integral());
static_assert(qualified.unqualified() == integer);
```

Use `consteval` when every call must be evaluated at compile time, such
as a helper dedicated to building a fixed table. Keep shared runtime
queries usable with ordinary arguments. Leave interning, lookup and
diagnostics at runtime. A `constexpr` query may consult storage on a
runtime path, as `Type::is_scalar()` does for compound types. Keep tests
for those paths with real storage in the
[model test](../src/test/cxx/sema2-model-test.cpp).

Check the [header allowlist](../src/bin/vtest/check-std-headers.cpp).
When evaluating a library facility, compare the actual alternatives with
the same semantics. For example, compare `Analysed<Expression>` with
`std::expected<Expression, Failure>`. An optional alone loses the failure
reason. Measure representative sizes, allocations, generated code and
undefined symbols at `-O0` and `-O2`. Check header cost, self-hosting and
supported host libraries under the project's flags. Record what was tested
and what remains unknown. See [the library research](RESEARCH-std-freestanding.md).

## Review a change

Choose checks that exercise the change. From the repository root with the
built tools on PATH, typical checks are

```sh
vtest --check layering --check
vtest --check cxx-record-writers
vtest --check std-headers
sema2-model-test
vtest diag -k sema2
vtest sema2
vtest cxx-run -k sema2 -j 6 -O 2
vtest sema2-model
```

- **Rule changes** — Check acceptance, the diagnostic and its location,
  and a nearby unsupported case. Vary declaration order or scope where
  relevant. Explain each changed ratchet entry. Exercise generated code
  at `-O0` through `-O3` when meaning or lowering changes.
- **Model changes** — Check construction, invalid access, owner identity,
  growth and overflow. An empty table's `next()` plus a large offset can
  exercise overflow without allocating billions of records.
- **Performance changes** — Vary one dimension at a time. To measure calls,
  keep locals fixed and use expression statements. To measure overload
  counts, hold call count fixed. Sample before printing statistics. Report
  instructions per item at several sizes, record sizes and table capacity.
  Table growth counts exclude temporary allocations and cannot tell
  whether a reallocation moved memory.
- **Temporary lists** — A rule's temporary list (arguments, candidates,
  declarators, parameters) is a `ScratchFrame<T>` on `context.scratch`,
  never an `OwnedArray`: frames nest last in first out, so nothing is
  allocated once the stack has grown to the longest list met.  A frame
  appends only while it is the top one (two lists filled in turn are one
  frame of pairs), and reads its elements by value, since an inner frame
  may move the stack.  `vtest sema2-model` fails when the analysis's heap
  calls, less the tables' and the scratch's growths, rise with N.

In the commit message, explain the old failure or cost, why the change
addresses it, the evidence and any remaining limitation. Separate a
correctness fix from a larger refactoring when each can be tested alone.

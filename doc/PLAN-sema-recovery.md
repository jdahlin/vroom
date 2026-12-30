# PLAN: sema semantic recovery and poison propagation

Open steps with an issue: [#2190](https://github.com/jdahlin/vroom/issues/2190).

Status (2026-12-24): SR0-SR4 done, SR5-SR8 open ("Implementation stages").

## Goal

Continue semantic analysis after an unsupported construct so that we can
discover all independently reachable implementation gaps in each file,
rather than only the first one encountered along each analysis path.

The immediate motivation is completing C++ specification coverage. We want
to run sema over real programs and the conformance suite and obtain an
actionable inventory of the remaining work, grouped both by source file
and standard subclause.

The same infrastructure should eventually support multiple high-quality
diagnostics for ill-formed programs, including suppression of cascading
errors, combining related diagnostics and explaining their causes.

Diagnostic presentation improvements are outside the current scope.
Design for them now and implement them later.

## Principles

- Analyse as much independent syntax as possible.
- Preserve semantic information that is known to be correct.
- Represent unavailable semantic information explicitly.
- Never invent semantic answers to continue analysis.
- Report each independently discovered failure once.
- Propagate the consequences of a failure without reporting them again.
- Recover at the smallest safe semantic boundary.
- Keep the successful analysis path fast and allocation-light.
- Keep recovery decisions separate from diagnostic presentation.
- Maintain the existing distinction between an unsupported construct
  and an ill-formed program.
- Never lower a translation unit containing semantic failures.

Recovery must not compromise the correctness of successful analysis.

## Current state

sema already has much of the infrastructure needed for recovery.

### Analysis results

`Analysed<T>` represents either a semantic result or a `Failed`.

`Failed` distinguishes two reasons:

- `Failure::Diagnosed`, an ill-formed program for which a diagnostic
  has been issued.
- `Failure::Unsupported`, a construct for which sema has no rule yet.

Rules propagate failures through `return value.failure()`.

`Checked` represents an analysis that produces no semantic value.

This is a good foundation. Retain the explicit propagation of failures
and the distinction between the two failure kinds.

### Recovery points

Several existing rules already recover from failures.

- Translation unit declarations.
- Namespace declarations.
- Member declarations and declarators.
- Deferred member function bodies.
- Templated declarations.
- Some initializers.
- Some statements in a compound statement.

A recovery point currently discards a failed result and continues with
the next independent construct.

Statement recovery is incomplete. In particular,
`StatementRules::compound_statement` continues after some diagnosed
errors but immediately propagates an unsupported result, abandoning
the remaining statements in the block.

### Refused names

`Context::names_refused` records names from declarations that could
not be analysed.

Lookup of an otherwise missing name recorded in a searched scope can
then propagate an unsupported result without issuing an undeclared-name
diagnostic.

This is an early form of poison propagation. It prevents some cascading
diagnostics but does not represent the exact semantic information that
was lost or the failure responsible for it.

### Diagnostics

`Diagnostics::not_yet` reports an unsupported construct immediately and
increments the error and refusal counts.

There is currently no general identity connecting an original failure
to the semantic results that depend on it.

Two properties of the counters matter to this plan.

The refusal count has a second use. `DeclarationRules::declaration` and
`StatementRules::declaration_statement` compare it before and after a
construct to learn whether anything inside was refused, and
`Diagnostics::refused_quietly` increments it for that reason without
reporting anything.

A refusal ignores `Diagnostics::Trap`. An ill-formed program under a
trap is counted and not reported; a refusal is reported and counted as
an error even there. A refusal in a discarded overload candidate or a
failed substitution is therefore a primary failure today, and fails
the translation unit.

### Test infrastructure

`vtest sema` already collects multiple refusals from a test, but only
those in the test's own file, not in the headers it includes.

Both suites find refusals by reading the diagnostic text
("vcc does not analyse ... yet [subclause]").

`vtest sema-programs` records the first refused subclause for a program.

Neither provides a complete inventory of independently reachable
implementation gaps within a translation unit.

### Parsing

The syntax tree is already available when sema starts analysis.
The primary work is resuming semantic analysis over the existing tree.

Syntax that the parser retained only as tokens remains a separate
limitation. Semantic recovery cannot discover constructs for which
the parser did not produce usable syntax.

## Semantic model

### Failures and poison

Distinguish three conceptual states:

| State | Meaning |
|---|---|
| Valid | The semantic result is known. |
| Failed | Analysis discovered a new problem. |
| Poisoned | The result depends on an earlier problem. |

A failure is an event. Poison is unavailable semantic information
resulting from that event.

A failed operation records the reason for its failure. A poisoned
operation refers to an existing failure.

For example, assuming `unsupported_N()` represents an independently
unsupported construct:

    void f()
    {
        auto x = unsupported_1(); // failure A
        int y = x + 1;            // depends on A
        auto z = unsupported_2(); // failure B
        int w = z + x;            // depends on A and B
        unsupported_3();          // failure C
    }

The desired result is three primary refusals.

The uses of `x` and `z` should not produce additional diagnostics about
missing declarations, invalid operands or conversions that could not be
determined because of the earlier failures.

The same mechanism should work when A, B and C are diagnosed errors
rather than unsupported constructs.

### Failure identity

Introduce a compact translation-unit-local identity for a failure.

Conceptually:

    struct FailureId {
        uint32_t index;
    };

    struct FailureRecord {
        FailureKind kind;
        Location location;
        // Rule, diagnostic information and optional context.
    };

    struct Poison {
        FailureId origin;
    };

The exact representation should follow the existing sema storage and
handle conventions.

A failure record belongs to the translation unit and remains valid for
the lifetime of its semantic analysis.

`Failed` should carry enough information to identify the original
failure when passed through `Analysed<T>`.

Initially, retain a single origin when propagating poison through an
operation with several poisoned inputs. Preserve the ability to represent
multiple contributing failures later without requiring a collection in
every semantic result.

Creating a new primary failure and propagating an existing failure must
be distinct operations.

Propagating a failure must not create another diagnostic record.

### Failure kind

Retain the distinction between:

- Unsupported language semantics.
- Diagnosed ill-formed programs.

Poison can originate from either.

A poisoned result inherits the relevant failure information from its
origin. Recovery must not turn an unsupported construct into an
ill-formed program or hide an independent diagnosed error.

Substitution failure, speculative analysis and other language-specific
forms of unsuccessful analysis require separate treatment. They are
not automatically primary failures.

### Partial semantic information

Poison the smallest unavailable semantic component.

For example:

    int x = unsupported();

The declaration exists and its type is `int`. The initialization could
not be established.

A subsequent operation that needs only the declared type may proceed.
An operation requiring the value or successful initialization must
respect the failure.

    auto y = unsupported();

The declaration and its name are known. Its deduced type is unavailable.

Lookup should find `y`. Operations requiring its type propagate poison.

    struct S {
        unsupported_type member;
        int valid;
    };

Some information about `S` may still be established.

- The class exists.
- Its scope exists.
- The member `valid` may have a known type.
- The declaration of `member` may be known.
- The class layout may be unavailable.
- Operations requiring complete class semantics may be unavailable.

Recovery should preserve the independently established information
without exposing incomplete information as a valid complete class.

### Semantic domains

Introduce poison support incrementally where it is needed.

| Domain | Information that may be unavailable |
|---|---|
| Declaration | Binding, entity or declaration properties |
| Type | Deduced, resolved or constructed type |
| Expression | Type, value category or expression semantics |
| Initialization | Conversion or initialization result |
| Constant evaluation | Constant value |
| Class | Completeness, bases, members or layout |
| Function | Signature, return type or body |
| Template | Substitution or instantiation result |

Avoid introducing a universal sentinel into every semantic domain
before there is a concrete recovery case requiring it.

In particular, avoid making every successful type and expression
operation pay for recovery unnecessarily.

Use the existing `Analysed<T>` mechanism where propagation is sufficient.
Introduce persistent poison representations where a failed result must
remain available to subsequent analysis.

### Direction: poison over accumulation in the rules

SR1 and SR5 recover by having each rule keep analysing and merge the
failures itself (`Failures`).  That puts recovery, precedence, traps and
independence into every rule, and it grows with each rule written.  The aim
is that whoever implements a language feature rarely thinks about recovery:

- traversal visits independent syntax, always;
- the semantic operation that consumes the results decides whether it has
  enough to go on, and otherwise propagates the poison;

```cpp
Expression lhs = expression(left);
Expression rhs = expression(right);
return binary_operator(lhs, op, rhs);   // poison in, poison out
```

`Analysed<T>` stays where analysis cannot go on: substitution failure and
missing prerequisites.  Poison must never pass for a valid expression or
type, every consumer has defined handling for it, and speculative analysis
(under a `Trap`) still short-circuits.

Tried on the binary, logical and comma operators (2026-12-22):

- No new representation was needed: `Analysed<T>` is the poison.  It cannot
  be read as a value without a check, and `poisoned(left, right)` merges the
  operands' failures in one place (where SR2's origins would be chosen).
- The short circuit is central: `operand_of_target` returns at once when the
  innermost `Trap` already holds a failure (`Diagnostics::doomed`), so the
  converted rules say nothing about traps.
- Cost on successful analysis: +0.01% instructions over the twelve largest
  `test/cxx/run` programs.  Result sizes are unchanged.
- Not shown by a test: the central short circuit.  Substitution walks the
  stored expression, not the syntax, and stops by its own code; no case was
  found where removing the check changes what is reported.
- Still in the rules: the two lines that analyse the operands and the one
  that asks.  An operation that takes `Analysed` operands itself would
  remove the third; that is a change to each operation's signature.

Done the same way (2026-12-22): assignment, pointer-to-member, subscript,
`va_arg`, vector conversion, and the trap tests of the conditional operator,
type traits, fold operands and a failed call's remaining clauses.
`InitializationRules::clause` and `DeclarationRules::type_id`, the other two
ways into syntax, ask `doomed()` as `operand_of_target` does.  Rules that
still ask `is_trapping()` decide something other than whether to traverse
(initialization of analysed operands, requirements, lambda captures).

## Recovery boundaries

A recovery boundary is a point at which analysis can continue with
independent syntax while preserving the failure of the enclosing
construct.

| Boundary | Continue with |
|---|---|
| Translation unit | Next declaration |
| Namespace | Next declaration |
| Class definition | Next member |
| Declaration | Next independent declarator |
| Function definition | Next independent part or following declaration |
| Compound statement | Next statement |
| Selection statement | Independently analysable branches |
| Iteration statement | Independently analysable components |
| Try block | Remaining handlers |
| Initializer list | Next independent initializer |
| Function call | Next independent argument |
| Binary expression | Other independent operand |
| Template instantiation | Next independent instantiation |

The existence of a syntax sibling does not guarantee semantic
independence. Each rule must establish which context is available
before analysing subsequent syntax.

### General recovery algorithm

For a sequence of independently analysable constructs:

1. Analyse the next construct.
2. On success, preserve its semantic result.
3. On failure, retain the failure identity.
4. Preserve any valid semantic information established by the construct.
5. Install poison for unavailable information needed by later analysis.
6. Restore transient semantic state.
7. Continue with the next independent construct.
8. Return a failed result for the enclosing construct if its semantics
   could not be completed.

An enclosing construct remains failed even when subsequent constructs
were analysed successfully.

Recovery must not silently convert an incomplete semantic result into
a successful result.

### Compound statements

The first target is:

    rules/statement/compound-statement.cpp

Extend the existing recovery mechanism to handle unsupported statements.

For example:

    void f()
    {
        unsupported_1();
        unsupported_2();
        unsupported_3();
    }

All three refusals should be reported.

The compound statement should still return a failure. Its incomplete
statement list must not be used as a valid function body.

Audit the existing `keeps_going` restrictions and document the semantic
state that prevents recovery for each excluded statement kind.

Preserve correctness of:

- Block scopes.
- Local declarations.
- Statement nesting.
- Labels and jumps.
- Switch and case tracking.
- Fallthrough analysis.
- Return type deduction.
- Exception handling context.
- Coroutine state.
- Deferred analysis.
- Scratch storage.

Post-processing that requires a complete statement list must be skipped
or adapted to incomplete analysis.

Today's failed path still runs `check_jumps(false)` and
`fallthrough_not_last` for their errors. That is right after a
diagnosed statement and wrong after a refused one: a label inside a
statement that was refused is missing from the list, and a jump to it
would be reported as a jump to an undeclared label. Once any statement
of the block was refused, these checks are skipped.

A block may now hold failures of both kinds, and callers branch on the
kind (`declaration_statement` does). The block returns
`Failure::Unsupported` when any of its statements was refused, and
`Failure::Diagnosed` only when all of its failures were diagnosed: the
suites leave a translation unit with a refusal unjudged, so a refusal
must never be hidden behind a diagnosed error.

### Nested statements

Recovery should work recursively.

    void f()
    {
        if (condition) {
            unsupported_1();
            unsupported_2();
        }

        unsupported_3();
    }

A failed nested compound statement should allow analysis of the
remaining outer statements.

Where possible, analyse the independent parts of a control statement.

    if (unsupported_condition()) {
        unsupported_1();
    } else {
        unsupported_2();
    }

Both branches may be analysable when their semantic context is known.

Special care is required for conditions that determine whether syntax
is semantically active, including `if constexpr`, dependent conditions
and discarded statements.

Do not analyse a branch as active when the language rules would require
it to be discarded.

### Declarations

Recover independently within declarations where possible.

    int a = unsupported_1(), b = unsupported_2();

Both initializers should be analysed.

The known common declaration specifiers and declared types should be
preserved.

    auto a = unsupported_1(), b = unsupported_2();

Both initializers may be analysed where their contexts permit it.
Checks requiring completed deduction across the declarators must
respect the unavailable results.

A failed declaration must preserve the correct scope and shadowing
behaviour.

    int x;

    void f()
    {
        auto x = unsupported();
        use(x);
    }

The use of `x` must not silently resolve to the outer declaration
because analysis of the local declaration failed.

### Expressions

Audit early failure propagation in expression rules.

    unsupported_1() + unsupported_2()

Both operands can often be analysed independently.

If either operand is poisoned, skip operations that require its missing
semantic information, such as overload resolution, conversions or
result type computation.

    f(unsupported_1(), unsupported_2());

Analyse independent arguments where their semantic context is available.

Avoid manufacturing argument types to complete overload resolution.

Some expressions require information from surrounding syntax or other
operands. Examples include:

- Contextually typed initializers.
- Overloaded function names.
- Template argument deduction.
- Braced initializer lists.
- Dependent expressions.
- Expressions whose analysis requires a selected overload.

Recovery must follow the actual dependency structure of the rule.

### Classes

Continue analysing independent members after a failed member declaration.

Preserve known member declarations, scopes and types.

Avoid computing or consuming an invalid class layout.

Audit:

- Base class analysis.
- Member lookup.
- Access control.
- Default member initializers.
- Deferred member function bodies.
- Implicit special member functions.
- Class completeness.
- Aggregate initialization.
- Virtual function and override analysis.

Build on the existing handling of refused members and unavailable layout.

### Templates

Template recovery requires particular care because the same failure
may be encountered through several instantiations and because some
unsuccessful analyses are expected by the language.

Preserve the distinction between:

- An unsupported construct in a template definition.
- An unsupported construct encountered during instantiation.
- An ill-formed specialization.
- Substitution failure.
- An unsatisfied constraint.
- A discarded statement.
- An unsuccessful speculative analysis.

Cache poisoned instantiation results where appropriate.

Repeated requests for the same failed instantiation should propagate
its existing failure rather than reproduce the entire diagnostic.

Independent instantiations must remain analysable.

Retain enough instantiation context to support future diagnostic notes
and instantiation traces.

## Semantic state and recovery safety

A recovery boundary must leave the context in a state suitable for
analysing its next independent construct.

Audit all mutable state used by rules, including:

- Current scope and enclosing scopes.
- Declaration and lookup tables.
- Current function and class.
- Template arguments and instantiation state.
- Expression evaluation context.
- Statement and control-flow nesting.
- Deferred work queues.
- Constant evaluation state.
- Overload resolution state.
- Diagnostic trapping.
- Scratch allocations.

Prefer scoped restoration for transient state.

Distinguish transient state from semantic information that must survive
recovery. A failed declaration may need to leave a poisoned binding in
the current scope even though its temporary analysis state is restored.

Avoid general-purpose rollback of all semantic mutations unless a
specific operation requires transactional behaviour.

Recovery from internal compiler errors, violated invariants or memory
corruption is outside the scope of this work.

## Diagnostics infrastructure

The immediate implementation should preserve existing diagnostic wording
and presentation.

The infrastructure should permit diagnostics to become richer without
requiring another redesign of semantic failure propagation.

### Structured records

A primary failure should eventually provide access to:

- Failure identity.
- Failure kind.
- Primary source location.
- Relevant source ranges.
- Standard subclause.
- Diagnostic identifier or description.
- Relevant semantic arguments.
- Instantiation context.
- Related failures.
- Associated notes.

Initially store only the information required for recovery and coverage
reporting.

Avoid eagerly formatting diagnostic strings when structured information
is available.

### Primary and consequential failures

A primary failure represents a newly discovered problem.

A consequential failure occurs because a required semantic result was
already unavailable.

For example:

    auto x = unsupported();
    auto y = x + 1;
    auto z = y + 1;

Only the original unsupported construct should produce a primary
diagnostic.

The subsequent expressions propagate its identity.

This suppression should be based on semantic dependencies. Avoid
suppressing diagnostics solely because an earlier error occurred in
the same statement, scope or file.

### Independent failures

An independent error must remain visible even in a poisoned context.

    auto x = unsupported();
    int y = x + undeclared;

Where lookup of `undeclared` can be performed independently, its
diagnostic should still be available.

The unavailable semantics of `x` should suppress only checks that
actually depend on them.

This holds only from SR4 on. Before poisoned declarations exist, a
diagnosed error that follows a refusal may be a consequence of the
information the refusal lost, and nothing tells the two apart. Until
SR4 a diagnosed error after the first refusal of a translation unit is
not trusted: the suites already let any refusal decide the outcome,
and the inventory lists refusals only.

### Diagnostic transactions

Prepare for diagnostic collection that can be committed or discarded
by speculative analysis.

This is relevant to:

- Template argument deduction.
- Substitution failure.
- Constraint checking.
- Overload resolution.
- Alternative interpretations.
- Speculative semantic queries.

Preserve the existing semantics of diagnostic trapping while introducing
failure identities.

A refusal is reported under a trap today (see "Current state"). Keep
that until SR7, and record in the failure whether a trap was open when
it was reported, so that the inventory can tell a refusal on a
speculative path from one on the committed path.

A discarded diagnostic must not leave a dangling poison reference in
committed semantic state.

### Future diagnostic improvements

The following work is deliberately deferred:

- Improved diagnostic wording.
- Combining related primary diagnostics.
- Diagnostic notes explaining dependencies.
- Candidate and overload explanations.
- Fix-it suggestions.
- Source highlighting.
- Instantiation traces.
- Diagnostic ordering and prioritization.
- User-facing error limits and presentation policies.

The recovery infrastructure should retain the information needed to
implement these later.

## Coverage reporting

The primary user of the initial recovery work is specification
implementation.

We want to answer:

- Which unsupported constructs remain in each file?
- Which standard subclauses account for the most refusals?
- Which implementation gaps affect the most programs?
- Which gaps are repeated through common headers?
- Which gaps prevent further semantic analysis?
- How much new syntax becomes reachable after implementing a rule?

### Per-file reporting

Collect every independently reported refusal.

Example:

    example.cpp
       42:17  [expr.prim.lambda.capture]  ...
       68:12  [temp.dep]                  ...
      104:21  [over.match.funcs]          ...

      3 independent refusals

Retain source file, line, column, standard subclause and the description
of the unsupported construct.

Distinguish the translation unit being compiled from the source file
containing the refusal.

### Aggregate reporting

Provide an aggregate view across the selected programs and tests.

Example:

    Subclause                     Sites    Files    Programs
    [expr.prim.lambda.capture]       87       24          31
    [temp.dep]                      142       38          46
    [over.match.funcs]               45       19          22

Report separate counts for:

- Total refusal occurrences.
- Distinct source sites.
- Affected source files.
- Affected translation units or programs.

A refusal in a frequently included header should be identifiable as
one source site affecting many programs.

Preserve the refusal description as well as the subclause. Several
independent implementation gaps may belong to the same subclause.

### Test suite integration

Extend `vtest sema-programs` to retain all refusals.

Reuse or share the refusal collection logic already present in
`vtest sema` where practical.

The inventory is asked for with a `vtest` option (`Options` in
`src/bin/vtest/suite.h`), not an environment variable. It is a report
of a run, never a list of accepted failures that a test is judged
against.

Decide in SR3 whether the suites go on reading the diagnostic text or
sema writes the records itself (a `-fcxx-dump` output). Reading the
text is enough for file, line, column, subclause and description; the
failure kind, the identity and the trap mark of SR2 need the records.

Initially keep the expanded inventory separate from existing regression
expectations.

Preserve the distinction between:

- Successfully analysed programs.
- Programs containing unsupported constructs.
- Programs rejected by semantic diagnostics.
- Internal compiler failures.

Do not allow additional refusals to hide an internal compiler failure.

A program containing an unsupported construct remains unjudged for
conformance according to the existing suite policy.

### Machine-readable inventory

Provide a machine-readable representation suitable for comparison
between runs.

Conceptual fields:

    translation_unit
    source_file
    line
    column
    subclause
    description
    failure_kind
    failure_id

Failure identities are local to an analysis run. Use source information
and rule information for comparison across runs.

Where practical, provide deterministic output independent of compilation
order and parallel execution.

### Measuring progress

Track:

- Programs fully analysed.
- Programs with refusals.
- Distinct refusal sites.
- Distinct unsupported implementation cases.
- Affected files per implementation case.
- Newly reachable refusals.
- Previously reported refusals that disappeared.

An increase in reported refusal sites can represent progress when
recovery improves or an earlier blocker is implemented.

Avoid using the total refusal count alone as a monotonic progress
metric.

Until SR2 and SR4 the inventory is an upper bound on the independent
gaps. Only a missing name is refused quietly today; other consequences
of a refusal, such as a class left without a layout by
`Context::member_refused`, may report a refusal of their own. SR0
measures how large this is.

The long-term objective is successful analysis and conformance.

## Implementation stages

| Stage | What | Status |
|---|---|---|
| SR0 | baseline and recovery tests | done |
| SR1 | a block goes on after a refused or diagnosed statement; a failed head leaves the other parts analysed | done |
| SR2 | failure identity: `Failed` carries the index of a `FailureRecord` | done; nothing outside sema reads the records yet |
| SR3 | the refusal inventory: `vtest sema --inventory DIR`, `vtest sema-programs --inventory DIR` | done |
| SR4 | a refused declaration's uses are refused quietly | done; an unavailable type has no representation (`refused_names` stands for a lost declaration) |

Still hidden after them: a class after a failed base-clause, declarators of a
failed decl-specifier-seq, enumerators after a failed one, and independent
operands (SR5).

### SR5. Expression and initialization recovery

Extend recovery within individual statements.

- Audit early returns in expression rules.
- Analyse independent operands.
- Analyse independent arguments.
- Recover between independent initializers.
- Preserve known expression properties.
- Propagate unavailable semantic information through dependent checks.
- Respect evaluation and instantiation contexts.

Prioritize expression forms responsible for the largest number of
hidden implementation gaps.

Acceptance:

- Multiple independent refusals in a single expression are visible.
- Dependent conversions and overload checks do not produce cascades.
- Discarded and unevaluated contexts preserve their language semantics.
- No substitute semantic values are introduced.

### SR6. Class and deferred analysis recovery

Extend partial semantic information through classes and deferred work.

- Recover between members.
- Preserve independently known member information.
- Track unavailable completeness and layout.
- Audit deferred initializers and function bodies.
- Prevent incomplete class state from being consumed as valid.
- Audit implicit declarations and special member functions.

Acceptance:

- Independent members and bodies remain analysable.
- Invalid layout information is never consumed.
- Deferred analysis preserves failure identities.
- Class recovery does not introduce incorrect lookup results.

### SR7. Template and instantiation recovery

Extend recovery through template analysis.

- Decide what a refusal under a trap is: today it is reported and
  fails the translation unit even when the candidate or substitution
  it came from is discarded.
- Preserve substitution and constraint semantics.
- Cache failed instantiation results.
- Propagate existing failure identities.
- Continue independent instantiations.
- Preserve instantiation context.
- Audit speculative diagnostic handling.

Acceptance:

- Repeated requests for a failed instantiation do not reproduce the
  same primary failure unnecessarily.
- Independent instantiations remain analysable.
- Substitution failure does not become an ordinary diagnostic.
- Unsupported semantics are not mistaken for substitution failure.
- Speculative failures do not leak into committed semantic state.

### SR8. Diagnostic improvements

Future work, after specification coverage is substantially complete.

- Structured diagnostic arguments.
- Related diagnostics and notes.
- Multiple contributing failure origins.
- Diagnostic grouping.
- Source ranges and highlighting.
- Fix-it suggestions.
- Improved overload and template diagnostics.
- Presentation and prioritization policies.

SR1 through SR7 should make this possible without replacing the semantic
recovery model.

## Testing

Maintain focused tests for recovery independently of broad conformance
and program suites.

### Independent failures

- Multiple unsupported declarations.
- Multiple unsupported statements in one function.
- Multiple unsupported statements in nested blocks.
- Multiple unsupported declarators.
- Multiple unsupported expression operands.
- Multiple unsupported arguments.
- Multiple unsupported class members.
- Multiple independent template instantiations.

### Consequential failures

- Use of a failed declaration.
- Repeated use of a poisoned variable.
- Chained type deduction failures.
- Member access through a poisoned type.
- Conversion from a poisoned expression.
- Constant evaluation depending on a failed initializer.
- Repeated instantiation of a failed specialization.

### Partial semantic information

- Known declared type with failed initialization.
- Failed deduction with a known declaration name.
- Failed local declaration shadowing an outer declaration.
- Class with a failed member and independently valid members.
- Function with a valid signature and failed body.

### Mixed failures

- Unsupported construct followed by an independent diagnosed error.
- Diagnosed error followed by an independent unsupported construct.
- Independent errors within a poisoned expression.
- Several failures with different origins contributing to one result.

### State restoration

- Nested scopes.
- Labels and jumps.
- Switch statements.
- Loops and condition declarations.
- Lambda bodies.
- Exception handlers.
- Deferred member analysis.
- Template instantiation.
- Diagnostic trapping.

### Regression requirements

- Existing valid programs retain their semantic results.
- Existing supported constructs do not become unsupported.
- Recovery does not hide genuine regressions.
- No poisoned translation unit reaches lowering.
- No new crashes, assertions or invalid memory accesses.
- Successful-analysis performance remains within the established
  baseline.

## Performance

Recovery is primarily an error-path operation.

Keep the successful path inexpensive.

- Allocate failure records only when failures occur.
- Use compact handles for persistent failure identities.
- Avoid per-expression diagnostic collections.
- Avoid copying diagnostic strings during propagation.
- Avoid enlarging common semantic nodes without measuring the cost.
- Allocate additional dependency information lazily.
- Reuse existing scope and semantic storage where appropriate.
- Measure successful and unsuccessful analysis separately.

A translation unit with many unsupported constructs may legitimately
take longer once more syntax is analysed.

Distinguish the cost of analysing newly reachable syntax from the
overhead introduced by the recovery infrastructure itself.

## Non-goals

- Inventing substitute semantic results.
- Implementing missing language rules through recovery.
- Lowering partially analysed translation units.
- Recovering from internal compiler errors.
- Replacing the parser's syntax recovery.
- Rewriting all semantic result types in advance.
- Implementing a complete diagnostic presentation framework now.
- Guaranteeing discovery of constructs whose semantic prerequisites
  remain completely unavailable.

## Priorities

SR0 to SR4 are done (2026-12-22).  **Specification implementation is the
primary focus again.**  SR5 to SR7 are picked up only when a gap being
implemented, or a real program, hides refusals behind it.

The objective is to discover every independently reachable unsupported
construct while preserving enough information to build excellent
diagnostics in the future.

# Making C++ semantic analysis read like the standard

Proposal, 2026-12-19. No implementation steps claimed complete here.
The inventory follows main at `dfdb604811`. [#1476](https://github.com/jdahlin/vroom/pull/1476)
provides the typed handle migration and [#1478](https://github.com/jdahlin/vroom/pull/1478)
at `119a1702a7` is the worked example. Both were open when this was written.
Reconcile their landed versions before touching shared interfaces. Skip work
they already cover. This document can land independently.

[PLAN-cxx-sema](PLAN-cxx-sema.md) tracks language support.
[PLAN-sema-handles](PLAN-sema-handles.md) owns handle representation and
[SEP-1](SEP-1.md) owns isolation of read-only queries. This plan tracks how
we express existing rules, including their failure paths and mutations.
Paths below are relative to `src/frontend/cplusplus/sema/` unless qualified.
Use the C++20 draft in `work/spec/cxx-spec/`, recording later defect reports
and implementation choices separately.

## What should a reviewer see?

Open `declaration/enum-specifier.cpp` at `enum_specifier_rules`, then follow
`EnumerationDefinition` in `declaration/enumeration.cpp` and the handles in
`src/include/frontend/cplusplus/sema/enum.h`. The grammar supplies the parts,
the head answers redeclaration questions, and one definition owns the
previous value, range and closing brace. A reader can see when each name
becomes visible and when its type changes. Keep that ordering explicit.

For example, the intended shape of the next conversion work is this
illustrative pseudocode. The two branches implement [dcl.enum]/5.

```cpp
if (auto underlying = definition.fixed_underlying())
    return converted_constant_expression(initializer, *underlying);
return integral_constant_expression(initializer);
```

The conversion layer selects the conversion function. The definition
retains the value and type before the closing brace. Test a class with
both int and unsigned char conversions, a narrowing result, and an
unfixed enum. A shorter caller that loses one of those distinctions fails
review.

| Question | Where the answer belongs |
|---|---|
| What did the programmer write? | Generated syntax view or a small parts object. Keep source locations and absent syntax. |
| What does this name denote here? | Lookup result with the selected binding, naming class and relevant paths. Keep declaration identity distinct from entity identity. |
| What may this entity do? | A const query on the narrowest handle. Share the same rule across consumers. |
| What changes and when? | A declaration or definition object with explicit writes, a bounded lifetime and a recovery path. |
| Who orders the rules and diagnoses failure? | The clause entry point on SemanticAnalysis. Preserve the location and reason returned by a helper. |
| How are records stored? | Table, interner, binding or semantic tree implementation. Convert handles to indices there. |

### C++ conventions

- Use `Optional<T>` for absence and `Analysed<T>` for a fallible value.
  Keep ill-formed, unsupported, dependent and speculative failure distinct.
  Use `AnalysisResult` for judgments. Propagate explicitly without VTRY
  variants in migrated rules. Avoid dummy result variables and output pairs.
- Use scoped enums for alternatives and predicates for yes/no questions.
  Use typed flags only for independent properties that callers combine.
  Keep flag tests behind named queries. Derive facts already encoded by a
  value. An absent initializer, an unknown value and zero are different.
- Prefer typed ranges over table walks. Use constrained templates when two
  real callers share the algorithm and constraints express its requirements.
  Keep distinct overloads when diagnostics or rules differ. Follow the
  header allowlist and arena lifetime rules. Never retain a table reference
  across an operation that can grow it.
- Reuse existing identifiers until an end-to-end typed path is available.
  Avoid conversions to raw integers in rule code. Keep storage size,
  allocations and traversal count visible in review. Avoid a translation-unit
  scan for a question about a single scope.

## How to schedule the work

Start with I1–I3, then B1–B3. Start Y after I2 in parallel. Use B3 as the first review of the approach
outside enum. I4–I6 are independent, demand-driven infrastructure. Take
them when the first consumer needs them. Avoid a front-end-wide API change
before trying the API on a single rule.

Each numbered item below is a **PR boundary**. In the clause tables each
arrow starts another PR, numbered left to right (D1, D2, ...). The final
column gives example witnesses for the series. Supply a focused witness
for every PR. If a single item spans several independent rules, split it
into lettered PRs by paragraph or expression kind before starting. Keep
one owner, one observable contract and its callers together. Leave a
forwarding adapter where a later series still uses the old interface and
name its removal step. Keep correctness fixes separate from mechanical
moves so each change can be reviewed and reverted independently.

### Shared work with a first consumer

| PR | Deliverable and boundary | Evidence |
|---|---|---|
| I1 | Record a baseline by clause for raw storage reads and writes, VTRY variants, and untyped result parameters. Classify exemptions in entities.cpp, types.cpp and semantic-tree.cpp. Start with the existing source checks. | Show the inventory for enum and name lookup, including one justified storage use. No global zero threshold. |
| I2 | Exercise the existing Analysed and Optional contracts in one fallible type lookup. Change the shared API only if a missing operation is demonstrated. | Success, absent name, diagnostic, unsupported syntax and silent speculation retain distinct outcomes. |
| I3 | Give one scope query a typed binding result and one writer. Reuse the lookup result from #1478. Preserve ambiguity and access provenance through the caller. | Two bases introducing one enumerator, private re-export and explicit qualification. |
| I4 | Pilot a typed identifier from token to one scope lookup. Keep interning and hashing at the boundary. Decide whether to extend it after reviewing the diff. | Anonymous declaration, same spelling in two scopes and token location survive. |
| I5 | Audit one record with independent properties. Reuse an existing typed flag facility if possible. Introduce a shared one only with a second consumer. | Check combinations, invalid cross-kind operations and record layout. Retain ordinary predicates where sufficient. |
| I6 | Extend an existing source check to ratchet completed rule files. Scope exceptions to named storage functions and explain each. | A temporary forbidden access fails locally and a legitimate interner write passes. |

### Finish the reference case

These are follow-ups to #1478 if still open on main. They can run alongside
the infrastructure work. Keep each with its own regression.

| PR | Scope | Witness |
|---|---|---|
| E1 | Check access to the named alias template before discarding its declaration in favor of the resulting type, [class.access]/4. | Private and protected aliases fail from outside, public and friend uses succeed. |
| E2 | Resolve dependency of using enum in template definitions, [enum.udecl]/1 and [temp.dep.type]/9–10. Replace the token spelling heuristic. | Alias of T and nested enum of the current instantiation. Compare an alias that ignores T with [temp.alias]/2–3 and record the edition decision. |
| E3 | Recover at each using declaration. | Two bad specializations of the same alias and two bad declarations in one template each report both locations without duplicate instantiation errors. |
| E4 | Reconcile the paragraph audit with the actual tests. | Verify older quotations locally, distinguish refusals from diagnostics and record both function-template declaration orders. |

### Foundations and the first complete clause

| Series | Start after | PRs in order | Witnesses |
|---|---|---|---|
| B — basic/name-lookup | I3 | B1 direct scope lookup → B2 hidden type lookup → B3 qualified lookup → B4 unqualified lookup → B5 lookup through using-directives | Hidden class in both declaration orders, inline namespace, block shadowing and ambiguity |
| U — declaration/using-declaration | B3 | U1 namespace imports → U2 individual class imports → U3 overload sets → U4 repeated imports and conflicts | Variable after imported class, class after using enum, derived class hiding an imported enumerator, conflicting imports |
| N — basic/translation-unit and declaration/namespace-definition | B5 | N1 local declaration → N2 namespace redeclaration → N3 namespace reopening → N4 linkage-specification | Block extern, unnamed namespace and conflicting linkage |
| Y — types.cpp and basic | I2 | Y1 fundamental-types queries → Y2 compound type construction → Y3 cv and reference normalization → Y4 literal-types | Type identity, reference collapsing and incomplete class |
| D — declaration | Y3, B3 | D1 simple-type-specifier → D2 decltype-specifier → D3 type-id → D4 decl-specifier → D5 declarator-meaning → D6 parameter-declaration-clause | Parenthesized id, pointer to array, parameter adjustment and redeclared parameter |
| S — declaration | D6, N2 | S1 simple-declaration → S2 placeholder-type-specifier → S3 structured-binding → S4 attribute-specifier | Point of declaration, auto deduction, tuple binding and attribute placement |

After B3, Y and N can progress independently of U. Finish U before
changing inherited lookup. Keep lookup separate from access checking so
an inaccessible declaration still participates in overload resolution.

### Classes, expressions and overloads

These areas call one another. Keep the existing implementation behind
typed adapters while migrating one side. The prerequisites refer to
the new interfaces only. Existing behavior remains available throughout.

| Series | Start after | PRs in order | Witnesses |
|---|---|---|---|
| C — class | U2, D6 | C1 class-specifier and class completion → C2 base-clause lookup merge → C3 access paths → C4 friend → C5 bit-field → C6 class layout queries in class.cpp | Incomplete class, virtual diamond, inaccessible base, friend and zero-width field |
| X — expression | B5, Y3 | X1 expression dispatch and meaning → X2 primary-expression → X3 id-expression → X4 member-access after C3 → X5 pointer-to-member-operator | Value category, qualified name, object access and ambiguous base |
| V — expression and overload | X3, Y3 | V1 standard-conversions by conversion family → V2 pointer-to-member-conversions → V3 implicit-conversion-sequence → V4 conversion-ranking | Promotion vs conversion, qualification, reference binding and ties |
| O — overload | V4, C3 | O1 call-candidates → O2 operator-candidates → O3 builtin-candidates → O4 overload-resolution → O5 function-address → O6 operator-function → O7 literal-operator | ADL, hidden friend, deleted best candidate, address of overload and suffix lookup |
| J — class and overload | O4 | J1 conversion-function → J2 user-defined-conversion → J3 constructor selection → J4 declaration/initializer by initialization form → J5 default-argument | Explicit conversion, narrowing, list initialization and default argument visibility |
| K — expression | J2 | K1 constant-expression judgments → K2 converted constant expressions with enum as first caller → K3 constant-evaluation by node family → K4 folding | Fixed and unfixed enum, overflow, short circuit and lifetime end |
| M — class | J4, K1 | M1 special-members → M2 deleted-special-members → M3 implicit-assignment → M4 triviality → M5 virtual-function → M6 defaulted-comparison | Suppressed move, deleted copy, triviality, final overrider and comparison category |
| P — expression | O4, J4 | P1 postfix-expression by operation → P2 unary-expression → P3 binary-expression → P4 assignment-expression → P5 cast-expression by cast kind → P6 destructor-call | Candidate selection, sequencing, compound assignment, invalid cast and lifetime |
| A — allocation | O4, J4 | A1 basic/allocation-functions → A2 new-expression → A3 delete-expression | Placement overload, array construction failure and sized delete |

For V1 split promotions, numeric conversions, pointer conversions and
qualification. For J4 start with scalar initialization, then references,
aggregates and lists. For K3 start with literals, then calls, objects and
control flow. Preserve diagnostic traces and evaluation limits in each.

### Templates, bodies and extensions

Start T early alongside C. It gives E2 a reusable dependency query if the
enum fix has not already supplied one. Do not wait for all expression
families before migrating template declarations.

| Series | Start after | PRs in order | Witnesses |
|---|---|---|---|
| T — template names | D3, B3 | T1 declared-templates → T2 template-argument → T3 alias-template → T4 typename-specifier and dependency → T5 definition-check → T6 variadic-template → T7 template-parameter-object | Alias defaults, dependent member, uninstantiated error, empty pack and object identity |
| R — template selection | T6, V4 | R1 argument-deduction by context → R2 partial-ordering → R3 constraints by operation → R4 partial-specialization → R5 specializations → R6 deduction-guide | Substitution failure, ambiguous ordering, short-circuit constraint and CTAD |
| G — template definitions | T5, C3 | G1 class-template → G2 function-template → G3 variable-template → G4 member-template → G5 friend-template → G6 member-definition → G7 instantiation.cpp by deferred operation | Conflicting function template, dependent friend, deferred enum and repeated instantiation |
| F — functions and statement | D6, J4 | F1 function-definition → F2 deleted-definition → F3 statement dispatch → F4 compound-statement → F5 declaration-statement → F6 expression-statement → F7 selection-statement → F8 iteration-statement → F9 labeled-statement → F10 jump-statement | Parameter scope, deleted function, switch labels, range-for and jump across initialization |
| L — expression | F5, C1 | L1 lambda-capture → L2 closure-type → L3 lambda-expression | Capture defaults, init-capture and generic call operator |
| H — exception and coroutines | F10, K1 | H1 noexcept-specifier → H2 expression/throw-expression → H3 try-block → H4 declaration/coroutine-definition by promise, await and return | Dependent noexcept, rethrow, handler ordering and suspend points |
| Z — ext by vendor | Relevant owning rule | Z1 builtin-registry and feature-checks → Z2 traits by family → Z3 builtin folding and invocation → Z4 vector, matrix and atomic operations → Z5 attributes and diagnostics → Z6 vendor syntax and ABI hooks | Unsupported builtin, incomplete type, lane mismatch, ignored attribute and target-specific refusal |

Split each Z item by vendor and then by individual builtin or grammar
production. Inventory `ext/clang`, `ext/gnu`, `ext/microsoft` and `ext/vcc`
in I1. Keep edition gates and vendor behavior in those files. Route shared
language rules through the same interfaces as their standard callers.

### Close each boundary as its last consumer moves

| PR | Trigger | Exit condition |
|---|---|---|
| Q1 | First migrated diagnostic path | intro/diagnostics and diagnostic-messages.inc preserve the first failing location, notes, recovery and speculative silence. Repeat by diagnostic family. |
| Q2 | Last writer of each entity family | entities.cpp owns allocation and record mutation. Remove the corresponding temporary adapter and verify prefix reuse. |
| Q3 | Last producer of each node family | semantic-tree.cpp and semantic-kinds.inc expose typed construction and traversal. Check dumps, lowering and ABI consumers before removing old accessors. |
| Q4 | Last caller of each shared entry point | semantic-analysis.cpp and the internal and public sema headers retain only necessary orchestration and interfaces. Remove stale declarations and includes. |
| Q5 | All series reconciled with current main | Compare with I1, account for every remaining storage escape, macro and uncovered file, and link open language gaps to their owning clause. |

## Review and verification for every PR

1. Pick a stable clause label and paragraph from the local draft. Trace the
   grammar, lookup, judgment, publication and recovery for one input. List
   which of those change. Cite the paragraph at the decision and summarize
   it in project language. Keep standard text out of the repository.
2. Pin one accepted case, one rejected case and the boundary most likely to
   regress. Choose the language edition explicitly. Check that a negative
   test reaches the intended rule. A parser refusal cannot stand in for a
   semantic diagnostic. For a bug fix confirm the test fails before it.
3. Build the changed files independently with `cplusplus-check`. Run the
   relevant vtest selectors, then `cxx-sema`, `diag` and `cxx-spec` for
   shared rule changes. Check `cxx-run` at -O0 and -O2 for observable values
   and lifetimes. Add -O3, ABI, mangling, EH and prefix coverage when those
   consumers change. Run the existing source checks and verify generated
   syntax views when grammar changes. Keep parallel runs at six jobs.
4. A mechanical PR preserves verdicts, diagnostics and generated behavior.
   Investigate snapshot drift before updating any reference. Track the
   reported cxx-sema snapshot issue separately and verify regeneration on
   unchanged inputs before relying on it. Keep parser changes and their
   generated views together.
5. Check hot paths for additional allocations, repeated lookup, copying
   and record growth. Record any unverified cost. No performance equivalence
   is assumed. Follow the repository's performance process for optimization
   work.
6. Update the row or append a progress entry with the step ID, PR, clauses,
   checks, remaining adapter and next owner. Mark a series complete only
   when a reader can follow each rule without decoding entity storage,
   unexplained flags or macro control flow. Track known differences in the
   clause audit as standard behavior, extension, implementation choice,
   unsupported input or defect.

## Progress

| Step | State | Next action |
|---|---|---|
| I1 | Proposed | Reconcile #1476 and #1478 with main and publish the inventory. |
| E1–E4 | Review findings | Reproduce against the landed enum code before scheduling fixes. |

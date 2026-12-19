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

On main at `dfdb604811`, `enum_specifier_rules` in
`declaration/enum-specifier.cpp` keeps the previous value and range locally.
`Enum::define` in `declaration/enumeration.cpp` handles the closing brace.

In [#1478 at 119a1702a7](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/declaration/enumeration.cpp#L359),
`EnumerationDefinition` takes ownership of that state and its `finish`
operation handles the closing brace. The grammar supplies the parts,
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

## Design each clause in pseudocode first

Once its shared infrastructure is available, design the **whole semantic
operation** before editing its callers. Start from the grammar and the
standard's questions in their required order. The inventory tells us where
the old behavior lives. The design determines which code to keep, move or
replace. Several table lookups may disappear behind one operation.

1. **Write the rule.** Put a short C++-like sketch in the clause audit or
   PR description. Name the inputs, result and relevant paragraphs. Show
   when a name becomes visible, which decisions can be deferred, and where
   errors stop or permit recovery. Identify implementation choices and
   extensions separately. Keep the sketch independent of storage layout.
2. **Walk examples through it.** Trace an accepted program, a rejected
   program and a boundary case. Include the first diagnostic location and
   any changes visible to the next declaration. Check the existing tests
   and code for obligations the sketch missed. Review the algorithm before
   committing to helper signatures.
3. **Map operations to code.** For each line identify the existing typed
   query, writer or evaluator that implements it. Record any missing
   contract and its owner. Reuse working algorithms behind a narrow adapter
   where useful. Add shared support with tests before switching consumers.
4. **Wire up one complete path.** Implement the clause entry point in the
   order of the sketch. Connect real operations for all branches it reaches.
   Keep the existing path active until its replacement builds and passes.
   Remove the displaced code and temporary adapters as their last users
   move. Never land dummy successes or a second dispatch switch just to
   make a sketch compile.
5. **Compare the result with the sketch.** A reviewer should be able to
   match each decision to the clause and its tests. Explain deviations,
   especially diagnostic timing, substitution failure and partial writes.
   Keep durable decisions in the audit. Retire redundant pseudocode once
   the implementation itself communicates the rule.

### Worked example — introducing enumerators

For U, follow [enum.udecl]/1–3 and [namespace.udecl]/17 and /19. The
following sketch assumes a parsed using-enum-declaration and its destination
scope. Each fallible operation propagates its diagnostic or unsupported
result. The spelling of error propagation is omitted here.

```cpp
introduce_using_enum(declaration, scope)
{
    named = resolve_type_name(declaration.name(), scope);
    check_access(named.binding(), named.naming_class());
    enumeration = require_non_dependent_enumeration(named);
    require_reachable_definition(enumeration);
    for (auto enumerator : enumeration.enumerators()) {
        check_member_conflict(scope, declaration, enumerator);
        introduce_using(scope, declaration, enumerator);
    }
}
```

| Decision | How to connect it | Witness |
|---|---|---|
| Resolve and check the written name | B3 and C3 supply lookup and access information. Keep the selected alias binding even when its type is already known. Use existing access machinery until C3 lands. | A private member alias fails at its use. A public alias of the same enum succeeds. |
| Establish the enumeration | Use the TY4 projection and the dependency result from E2 or T4. Ask the existing member-enum machinery for a definition when required. | An opaque declaration alone is ill-formed here. An abandoned definition remains unsupported. A dependent alias is checked at template definition time. |
| Check declaration identity | U4 checks each introduced enumerator under [enum.udecl]/2. | Repeating an empty enum in a class introduces no members and passes the per-enumerator check. |
| Introduce each name | U1 and U2 share the binding writer with individual imports. Preserve access and source location. | Test a conflict on the second name and check what lookup and diagnostics see afterwards. |

Keep the Clang compatibility decision explicit. With `enum class E {};`
and `struct S { using enum E; using enum E; };`, the per-enumerator
model accepts the second declaration. Clang and [#1478's using_declared_once](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/declaration/using-declaration.cpp#L383-L389)
reject it. Preserve that behavior in the mechanical migration with a
separate whole-declaration check before the loop. Test both empty and
nonempty cases and review any policy change separately.

The order above is a review proposal. Verify diagnostic precedence and
recovery against the landed implementation. Keep E1–E4 behavior fixes
separately reviewable. The sketch does not require U to wait for later
class or template refactors.

## How to schedule the work

Start with I1–I3 and run the TY infrastructure alongside lookup. Use
enum as the first type consumer and B3 as the first design review outside
enum. I4–I6 and the [shared patterns](#shared-patterns-found-outside-the-type-table)
are demand-driven. Land only the infrastructure a clause needs before
implementing its design.

The clause tables name **work units and dependencies**. Each arrow gives
the proposed order, numbered left to right (D1, D2, ...). Start with one
sketch per coherent operation, even when it spans several units. Use the
following PR split for larger designs.

| PR | Review boundary |
|---|---|
| Design | Clause sketch, example traces and mapping to existing code. For a small change, include this in the implementation PR description. |
| Support | One missing shared contract and its tests per PR. Skip where existing operations suffice. |
| Integration | One complete observable behavior with its tests. Group all related call sites. Split by independent language cases if needed. |
| Retirement | Remove remaining adapters and enable boundary checks when the final consumer moves. Fold into integration whenever possible. |

Record the relevant step IDs on each PR. Keep correctness fixes separate
from mechanical moves. The example lists are acceptance criteria, not a
queue of individual replacements.

### Shared work with a first consumer

| PR | Deliverable and boundary | Evidence |
|---|---|---|
| I1 | Record a baseline by clause for raw storage reads and writes, VTRY variants, and untyped result parameters. Classify exemptions in entities.cpp, types.cpp and semantic-tree.cpp. Start with the existing source checks. | Show the inventory for enum and name lookup, including one justified storage use. No global zero threshold. |
| I2 | Exercise the existing Analysed and Optional contracts in one fallible type lookup. Change the shared API only if a missing operation is demonstrated. | Success, absent name, diagnostic, unsupported syntax and silent speculation retain distinct outcomes. |
| I3 | Give one scope query a typed binding result and one writer. Reuse the lookup result from #1478. Preserve ambiguity and access provenance through the caller. | Two bases introducing one enumerator, private re-export and explicit qualification. |
| I4 | Pilot a typed identifier from token to one scope lookup. Keep interning and hashing at the boundary. Decide whether to extend it after reviewing the diff. | Anonymous declaration, same spelling in two scopes and token location survive. |
| I5 | Audit one record with independent properties. Reuse an existing typed flag facility if possible. Introduce a shared one only with a second consumer. | Check combinations, invalid cross-kind operations and record layout. Retain ordinary predicates where sufficient. |
| I6 | Extend an existing source check to ratchet completed rule files. Scope exceptions to named storage functions and explain each. | A temporary forbidden access fails locally and a legitimate interner write passes. |

### TY — type table cleanup

#### Phase 1 — shared infrastructure

TY1–TY13 cover the inventory, queries and factories. TY14 prepares the check
in parallel. Keep these PRs in the type layer and its tests. Existing
callers continue through compatible entry points. Use the five examples
below to design and test the interfaces without editing five unrelated
rule files. If an existing view already meets the contract, record its
tests and skip that implementation PR.

On the main baseline, sema .cpp files contain 1,751 occurrences of
`type_table[`, including storage code. Count direct reads separately from
construction, interning and mutation. A low count alone says little if
a helper still hands the caller a generic Type record.

| PR | Needs | Infrastructure only | Contract to test |
|---|---|---|---|
| TY1 | I1 | Inventory reads, writes and factories by owning clause. Map existing views and assign each caller to a clause step. | Separate storage exemptions from outstanding migrations. |
| TY2 | TY1, I2 | Choose the SEP-1 context or a short-lived view bound to Types. Pilot one read-only projection. | Packed 32-bit QualifiedType, canonical identity, empty handles, prefix reuse and isolation between analyses. |
| TY3 | TY2 | Add fundamental, object, atomic and dependent classification queries. | cv void, function, reference, incomplete object and unresolved input. |
| TY4 | TY3 | Project named enum and class types to typed declarations. | Empty TypeIndex, wrong kind, forward declaration and completed definition. |
| TY5 | TY3 | Reuse PointerType for pointee and object-pointer queries. | Void, function and incomplete object pointees. |
| TY6 | TY5 | Expose placeholder classification through the same view. | Distinguish auto from a pointer to auto. |
| TY7 | TY3 | Reuse ArrayType for element and bound queries. | Zero, unknown and dependent bounds stay distinct. |
| TY8 | TY5 | Project a reference and its referred type. | Both reference kinds and cv on the referent. |
| TY9 | TY5 | Project a member pointer to its class and member type. | Data and function members. |
| TY10 | TY5 | Expose function result and a typed parameter range. | Variadic functions, repeated types and range lifetime across interning. |
| TY11 | TY10 | Expose the dependent noexcept parameter and its position. | Absent parameter, fixed noexcept and parameter at position zero. |
| TY12 | TY6 | Expose pack patterns and their dependency. | Empty pack, dependent pattern and unresolved placeholder. |
| TY13 | TY4 | Put named-type interning behind a typed factory. | Opaque declaration and definition share identity. Qualifiers stay outside the interned record. |
| TY14 | TY1, I6 | Prepare the type storage check with an initially empty set of migrated files. | A fixture catches a raw record read in a rule and permits canonicalization in types.cpp. |

Keep read-only projections separate from operations that intern or allocate.
Reuse existing handles and keep the backing table private. Reacquire records
after growth. The view must preserve the qualifiers of a pointee, element
or referred type even when the outer type is inspected without its cv.

#### Phase 2 — design the enum path, then integrate by clause

After TY1–TY14, sketch the complete enum path from declaration through
recovery and completion. Review TY15a–c together before splitting the
integration. Other series can continue unrelated work during phase 1.
Defer their type access changes until TY15c. The rows below map examples
to owning designs and inherit those clause prerequisites.

| Step | Caller and boundary | Acceptance case |
|---|---|---|
| TY15a | Enum recovery and named-type construction only, using TY4 and TY13. | Example 1. Abandon only unfinished definitions. Preserve identity across redeclarations. |
| TY15b | Remaining queries in enum-specifier.cpp, including atomic bases and fixed conversion targets. | Fixed and unfixed initializers retain their conversion rules. |
| TY15c | Finish enumeration.cpp and enable TY14 for both files. | Enum audit and diagnostic cases pass with no direct type storage access. |
| Y1 | Move basic/fundamental-types callers to TY3. | Preserve classification of incomplete and dependent types. |
| Y2 | Introduce one compound factory per PR before migrating callers of that family. | Interning the same type twice returns the same identity. |
| V1a | Object-pointer classification in standard-conversions.cpp using TY5. | Example 2. Include void, function and incomplete object pointers. |
| V2 | Member-pointer conversions using TY9. | Preserve inaccessible and ambiguous base diagnostics. |
| J4a | Array bounds in reference initialization using TY7. | Example 4. Preserve the location of the diagnostic. |
| J4b | Referred types in reference initialization using TY8. | Reference collapsing and cv preservation. |
| T6 | Pack patterns in variadic-template using TY12. | Empty expansion and unresolved pattern. |
| R1a | Paired pointer deduction using TY6. | Example 3. Cover unequal pointer depths in both directions. |
| R1b | Deduction of noexcept using TY11. | Example 5. Exercise both sides of the explicit argument count. |

After integration, reconcile the clause against TY1. Account for callers
that disappeared as well as those now using typed operations. Enable the
file check only after the last rule in that file moves. If a query is
missing, land the small shared operation first. Keep unrelated callers
out of that PR. Q4 removes forwarding adapters as their last callers move.
Q5 reconciles TY1 against the final tree.

#### Five acceptance examples

The **before** excerpts come from #1478 at `119a1702a7`. The **after**
snippets are proposed interfaces. TY2 decides where the context comes
from.

##### 1. Enum recovery

[Before in declaration/enum-specifier.cpp](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/declaration/enum-specifier.cpp#L159-L164)

```cpp
    if (r != AnalysisResult::WellFormed && type &&
        type_table[type].kind == Type::Kind::Enumeration) {
        auto enumeration = as_enumeration(type_table[type].entity).value();
        if (!enumeration.defined())
            declaring(enumeration).abandon();
    }
```

**After**

```cpp
if (r != AnalysisResult::WellFormed && type) {
    if (auto enumeration = type.as_enumeration();
        enumeration && !enumeration->defined())
        declaring(*enumeration).abandon();
}
```

Here type is a TypeIndex. TY4 must support that input directly or adapt it to the qualified-type query. Preserve the guard for index zero.

##### 2. Object pointers

[Before in expression/standard-conversions.cpp](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/expression/standard-conversions.cpp#L54-L63)

```cpp
bool SemanticAnalysis::is_object_pointer(QualifiedType t) const
{
    if (!is_pointer(t))
        return false;
    QualifiedType pointee = type_table[t.unqualified()].operand;
    const struct Type record = type_table[pointee.unqualified()];
    return record.kind != Type::Kind::Function &&
           !(record.kind == Type::Kind::Fundamental &&
             record.fundamental == FundamentalType::Void);
}
```

**After**

```cpp
bool QualifiedType::is_object_pointer() const
{
    auto pointer = as_pointer();
    return pointer && pointer->pointee().is_object();
}
```

Check the classification of every legal pointee before sharing the object predicate. Keep any change in dependent-type behavior separate.

##### 3. Placeholder deduction

[Before in template/argument-deduction.cpp](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/template/argument-deduction.cpp#L92-L101)

```cpp
bool SemanticAnalysis::deduces_placeholder_pointer(QualifiedType x,
                                                   QualifiedType y) const
{
    while (type_table[x.unqualified()].kind == Type::Kind::Pointer &&
           type_table[y.unqualified()].kind == Type::Kind::Pointer) {
        x = type_table[x.unqualified()].operand;
        y = type_table[y.unqualified()].operand;
    }
    return type_table[x.unqualified()].kind == Type::Kind::Placeholder;
}
```

**After**

```cpp
bool deduces_placeholder_pointer(QualifiedType pattern,
                                 QualifiedType argument)
{
    while (auto pointer = pattern.as_pointer()) {
        auto actual = argument.as_pointer();
        if (!actual)
            return false;
        pattern = pointer->pointee();
        argument = actual->pointee();
    }
    return pattern.is_placeholder();
}
```

Strip layers in pairs. A remaining pointer in the argument can still match a placeholder in the pattern.

##### 4. Array bounds in reference initialization

[Before in declaration/initializer.cpp](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/declaration/initializer.cpp#L481-L488)

```cpp
    const struct Type &target_array = type_table[t1.unqualified()];
    const struct Type &source_array = type_table[m.type.unqualified()];
    if (target_array.kind == Type::Kind::Array && target_array.bound_known &&
        source_array.kind == Type::Kind::Array && source_array.bound_known)
        return ill_formed(at,
                          "the initializer expression cannot be implicitly "
                          "converted to a prvalue of the referenced array type",
                          "dcl.init.ref");
```

**After**

```cpp
if (t1.is_array_of_known_bound() &&
    m.type.is_array_of_known_bound())
    return ill_formed(at,
                      "the initializer expression cannot be implicitly "
                      "converted to a prvalue of the referenced array type",
                      "dcl.init.ref");
```

Implement the predicate once using the array view. A missing bound and a bound whose value is zero must stay distinguishable.

##### 5. Deducing noexcept

[Before in template/argument-deduction.cpp](https://github.com/jdahlin/vroom/blob/119a1702a7/src/frontend/cplusplus/sema/template/argument-deduction.cpp#L17-L26)

```cpp
bool SemanticAnalysis::deduces_noexcept(QualifiedType p,
                                        size_t explicit_count) const
{
    const Optional<sema::PointerType> pointer = as_pointer_type(p);
    if (!pointer)
        return false;
    const struct Type &f = type_table[pointer->pointee().unqualified()];
    return f.kind == Type::Kind::Function && f.dependent_noexcept && f.entity &&
           static_cast<size_t>(entity_table[f.entity].value) >= explicit_count;
}
```

**After**

```cpp
bool deduces_noexcept(QualifiedType pattern, size_t explicit_count)
{
    auto pointer = pattern.as_pointer();
    if (!pointer)
        return false;

    auto function = pointer->pointee().as_function();
    if (!function)
        return false;

    auto parameter = function->noexcept_parameter();
    return parameter && parameter->position() >= explicit_count;
}
```

The function view returns a parameter only for a dependent noexcept specifier backed by a parameter. Its typed position replaces the generic entity value.

### Shared patterns found outside the type table

These examples come from [the #1478 review tree at 675ae08ab8](https://github.com/jdahlin/vroom/tree/675ae08ab8/src/frontend/cplusplus/sema).
They describe migration targets, not confirmed defects. The left column
links to the current operation. The middle column sketches a proposed
interface or invariant. The last column belongs in the caller's regression
tests. Preserve the existing type examples above as the TY acceptance cases.

Add these families to I1. For scale, the sema .cpp files at that revision
contain 780 occurrences of `semantics[` and 407 of `function_templates[`.
A table access inside its owner is expected. Review what the caller must
know before counting a use as a migration target.

Each numbered row in this section is a separate infrastructure PR. Start
after the listed prerequisites. Reuse an existing interface if it covers
the examples. Use the cases below to review the owning clause sketch.
Apply the prerequisites only to the paths that need them. A shared PR must not sweep its consumers. When
several families meet at one expression, migrate it once after all its
prerequisites land. For example, P1 needs the entity and node views
before replacing a nested lookup. Continue the TY, lookup and other
unrelated work in parallel.

| PR | Needs | Shared change | First consumer |
|---|---|---|---|
| I7 | I2, I3 | Inventory implicit conversions from sema::Node to EntityIndex. Add missing typed queries on handles and explicit writes on declaration objects. Keep the compatibility conversion until Q2/Q4 review the last users. | J4, class properties in initialization |
| I8 | I1 | Extend generated syntax views or a shared parts object for one grammar alternative at a time. Test absent children and source positions. | D5, then J3 for parenthesized declarators |
| I9 | I2, I7 | Expose template identity, parameter ranges and guide links from existing template handles. Keep template argument positions distinct from table offsets. | T1, template declarations |
| I10 | I5, I9 | Audit legal combinations of template state. Put named queries over today's storage and change representation only after testing the combinations. | T3 for aliases, R6 for guides |
| I11 | I2, I7 | Extend SemanticNode's existing typed accessors with checked, optional child projections. Keep indices stable and reacquire a view after tree growth. | P1, direct and indirect calls |
| I12 | I2 | Document and test try_substitution, probe_substitution and scoped restoration. Add a scoped operation only for a lifetime they cannot represent. | R3, requirements |
| I13 | I2, TY10 | Give ranking a typed outcome and an explicit policy for a missing viable function. Keep legacy output arguments at one adapter until O4. | O4, ranking |
| I14 | I11, TY4 | Separate evaluator object identity, element places and allocation state. Provide a checked query on the evaluation state. | K3, address evaluation |

#### I7 — entity handles that still expose storage

A typed parameter alone does not close this boundary.
[Node::operator EntityIndex](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/include/frontend/cplusplus/sema/node-type.h#L34)
allows a handle to flow straight back into the table. Track implicit
conversions as well as explicitly spelled index types.

| Before | After | Acceptance |
|---|---|---|
| [initializer.cpp L291–292](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/declaration/initializer.cpp#L291-L292) J4 reads lambda and destructor fields through a class type's entity. | Project to a class once and ask `is_closure_type()` and `destructor()`. | Preserve the distinction between an absent destructor record and a declared destructor. |
| [constructor.cpp L3681–3696](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/class/constructor.cpp#L3681-L3696) M1 gets a typed destructor, unwraps it repeatedly and updates three fields. | Ask the function about constraints and special-member properties. Let the class writer record an uncalled trivial destructor in one operation. | Unsatisfied constraint still diagnoses. A virtual destructor never takes the trivial shortcut. |

#### I8 — grammar reconstructed from offsets and tokens

| Before | After | Acceptance |
|---|---|---|
| [constructor.cpp L45–68](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/class/constructor.cpp#L45-L68) J3 checks four child positions to recognize a parenthesized special member. | D5 exposes the parenthesized declarator-id and parameters through DeclaratorParts. J3 decides whether the name denotes a constructor or destructor. | Check ordinary, parenthesized and wrapped declarators separately. |
| [argument-deduction.cpp L246–262](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/argument-deduction.cpp#L246-L262) R1 scans the entire alias definition for a typename token. | T3 exposes the defining type syntax. R1 identifies the non-deduced part of the qualified name using that structure. | Compare a qualified dependent member with an unrelated nested typename. Isolate any change of verdict in a separate fix. |

Keep token inspection when spelling is itself the rule. Generate a view
only if the parser already preserves the structure. Otherwise schedule the
parser change and its generated output together before moving the caller.

#### I9 — template metadata and parallel ranges

| Before | After | Acceptance |
|---|---|---|
| [constraints.cpp L762–778](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/constraints.cpp#L762-L778) T1 maps a template name to a record separately for head and trailing constraints. | Expose the declaration through the template handle and keep the two constraint queries distinct. | Missing record, head only, trailing only and both present. |
| [constraints.cpp L180–191](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/constraints.cpp#L180-L191) R3 computes the second parameter as `first_parameter + 1` and tests the first separately. | Ask a concept's parameter range whether it accepts the supplied arguments. Preserve the special single-argument rule. | One parameter, trailing pack, leading pack and wrong arity. |
| [argument-deduction.cpp L1370–1382](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/argument-deduction.cpp#L1370-L1382) R6 follows a guide record to a second template and compares a stored value with its parameter count. | Compare `parameter.position()` with `guide.class_template().parameters().size()` after the existing guide checks. | Separate the last class parameter from the first constructor parameter. |

#### I10 — flags, alternatives and predicates

| Before | After | Acceptance |
|---|---|---|
| [sema.h L9551–9568](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/include/frontend/cplusplus/sema.h#L9551-L9568) T3 sees is_class, is_alias, is_variable, is_concept and is_parameter on FunctionTemplate. | Audit construction sites for overlapping roles. Expose a declaration kind for exclusive alternatives and keep orthogonal roles independent. | Include ordinary functions with no special kind and template template-parameters standing for a class. |
| [sema.h L9585–9594](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/include/frontend/cplusplus/sema.h#L9585-L9594) R6 sees implicit_guide, explicit_guide and explicit_conditional. | Separate guide origin from the explicit-specifier and its unevaluated expression. Use named predicates at the caller. | An implicitly generated guide can come from an explicit constructor. Test conditional explicit before and after substitution. |

#### I11 — semantic tree traversal

| Before | After | Acceptance |
|---|---|---|
| [postfix-expression.cpp L4591–4609](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/expression/postfix-expression.cpp#L4591-L4609) P1 repeatedly indexes the right side of a comma node and then the entity table. | A checked comma view gives the right operand. Project its entity to a function for default argument lookup. | Preserve evaluation of the object expression in a static call, including side effects. An ordinary comma expression need not name a function. |
| [postfix-expression.cpp L4960–4972](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/expression/postfix-expression.cpp#L4960-L4972) P1 decodes call, callee and entity to identify a deferred comparison. | Use `call.direct_callee()` and query its implemented operator. Leave indirect calls without a direct callee. | Check deferred equality, three-way comparison and an indirect call. |
| [constant-evaluation.cpp L1478–1508](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/expression/constant-evaluation.cpp#L1478-L1508) K3 reads a conversion's kind from the general record and its operand from a typed view. | Read both from the same conversion view. Keep the evaluator responsible for address and lvalue rules. | Array decay and a null pointer conversion take different paths. |

#### I12 — temporary state and rollback

| Before | After | Acceptance |
|---|---|---|
| [constraints.cpp L329–359](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/constraints.cpp#L329-L359) R3 marks local parameter substitution, then evaluates requirements under two counters. | Bound the parameter rollback to the parameter list. Restore unevaluated and substitution depth independently on every exit. | A bad local parameter leaves the requirement unsatisfied. Later requirements short-circuit and the next declaration sees the original scope. |
| [constraints.cpp L560–593](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/template/constraints.cpp#L560-L593) R3 manually decrements substitution depth on early return and again on the normal path. | Scope the depth around expression analysis only. Retain the lookup horizon, atom range and surviving expression until constant evaluation finishes. | Distinguish invalid mapping, immediate substitution failure, hard error and unsupported evaluation. |

Compare the [existing substitution helpers](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/include/frontend/cplusplus/sema.h#L12314-L12345)
before generalizing. Restoring a counter and rolling back semantic writes
are separate decisions. A probe that always undoes writes cannot replace a
successful substitution whose result the caller still needs.

#### I13 — overload results and candidate state

| Before | After | Acceptance |
|---|---|---|
| [overload-resolution.cpp L614–638](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/overload/overload-resolution.cpp#L614-L638) O4 passes a chosen index, an optional output bool and a user-defined mode bool. | Return a typed selection through Analysed. Name the mode and the policy for no viable candidate. Keep the diagnostic at the original diagnostic location. | [overload-resolution.cpp L1243–1251](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/overload/overload-resolution.cpp#L1243-L1251) A permitted empty selection differs from unknown viability and a diagnosed failure. |
| [overload-resolution.cpp L639–652](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/overload/overload-resolution.cpp#L639-L652) O4 coordinates a flat conversion array with parallel viability and unknown-default arrays. | Give each candidate a view of its row, naming the object conversion separately from written arguments. Keep contiguous storage. | [overload-resolution.cpp L1321–1330](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/overload/overload-resolution.cpp#L1321-L1330) An unknown default matters for a winning or competitive candidate. A clearly worse candidate must not block selection. |

#### I14 — constant values and evaluator objects

| Before | After | Acceptance |
|---|---|---|
| [constant-evaluation.cpp L1355–1364](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/expression/constant-evaluation.cpp#L1355-L1364) K3 checks pointer kind, count, an element tag and bounds before reading an entity. | Ask the state for a declared object behind the address, then ask its function whether it is immediate. | A null address, element place or missing object must not index the object array. |
| [constant-evaluation.cpp L7570–7588](https://github.com/jdahlin/vroom/blob/675ae08ab8/src/frontend/cplusplus/sema/expression/constant-evaluation.cpp#L7570-L7588) K3 chooses a declared or allocated type by hand for a pointer conversion. | A checked object view supplies its declared or allocated type. Keep reference stripping and similarity in the conversion rule. | Raw storage and unknown objects retain the unknown outcome. A known incompatible type remains non-constant. |

At Q5 compare the I1 inventory with each migrated family. Record storage
exceptions by owner, any adapters left, and the next clause for uncovered
callers. Do not prohibit all indexing or token access by textual pattern.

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

| Series | Start after | Work units in order | Witnesses |
|---|---|---|---|
| B — basic/name-lookup | I3 | B1 direct scope lookup → B2 hidden type lookup → B3 qualified lookup → B4 unqualified lookup → B5 lookup through using-directives | Hidden class in both declaration orders, inline namespace, block shadowing and ambiguity |
| U — declaration/using-declaration | B3 | U1 namespace imports → U2 individual class imports → U3 overload sets → U4 repeated imports and conflicts | Variable after imported class, class after using enum, derived class hiding an imported enumerator, conflicting imports |
| N — basic/translation-unit and declaration/namespace-definition | B5 | N1 local declaration → N2 namespace redeclaration → N3 namespace reopening → N4 linkage-specification | Block extern, unnamed namespace and conflicting linkage |
| Y — types.cpp and basic | TY15c | Y1 fundamental-type callers → Y2 compound factories by family → Y3 cv and reference normalization → Y4 literal-types | Type identity, reference collapsing and incomplete class |
| D — declaration | Y3, B3 | D1 simple-type-specifier → D2 decltype-specifier → D3 type-id → D4 decl-specifier → D5 declarator-meaning → D6 parameter-declaration-clause | Parenthesized id, pointer to array, parameter adjustment and redeclared parameter |
| S — declaration | D6, N2 | S1 simple-declaration → S2 placeholder-type-specifier → S3 structured-binding → S4 attribute-specifier | Point of declaration, auto deduction, tuple binding and attribute placement |

After B3, Y and N can progress independently of U. Finish U before
changing inherited lookup. Keep lookup separate from access checking so
an inaccessible declaration still participates in overload resolution.

### Classes, expressions and overloads

These areas call one another. Keep the existing implementation behind
typed adapters while migrating one side. The prerequisites refer to
the new interfaces only. Existing behavior remains available throughout.

| Series | Start after | Work units in order | Witnesses |
|---|---|---|---|
| C — class | C1 needs U2 and D6. C2 also needs U4. | C1 class-specifier and class completion → C2 base-clause lookup merge → C3 access paths → C4 friend → C5 bit-field → C6 class layout queries in class.cpp | Incomplete class, virtual diamond, inaccessible base, friend and zero-width field |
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

| Series | Start after | Work units in order | Witnesses |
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

For a design-only PR, verify the paragraph references, traces and proposed
dependencies. Build and execution checks apply when code changes. For an
integration PR, link the sketch and explain any changes to its decisions.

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
| I2 | In review | #1483: `qualified_type_name` returns `Analysed<QualifiedType>`. |
| I3 | In review | #1484: typed read and writer were already on main (#1478); one caller migrated, class-specifier.cpp `bound_by_using_access` callers left. |
| I1 | In review | Inventory in [audit/sema-infrastructure.md](audit/sema-infrastructure.md), base d6e5d49ce1, #1478 merged, #1476 closed. Not re-traced: I7-I14 rows, ADL, untyped output parameters. |
| B3 | Design pilot | Sketch qualified lookup before changing its callers. Trace a hidden type, an ambiguous lookup and an inaccessible binding. |
| I7–I14 | Proposed | Add the eight shared patterns to I1. Track each example under its owning clause. |
| TY1 | Proposed | Classify the type table accesses in I1 and identify reusable views. |
| E1–E4 | Review findings | Reproduce against the landed enum code before scheduling fixes. |

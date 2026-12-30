# PLAN-sema-declarations: split DeclarationRules by ownership

Open steps with an issue: [#2191](https://github.com/jdahlin/vroom/issues/2191).

Status (2026-12-25): D0-D7 done.  `DeclarationRules` holds `Context &` alone
and has no friends; `vtest --check cxx-record-writers` keeps it so.
`declarations.h`: 1,435 lines before D1, 1,187 after it, 1,793 on 2026-12-25
before D3, 570 now.

## Problem

We split the files and kept the class.

`DeclarationRules` now covers declarations, class definitions, friends,
virtual functions, templates, constraints and explicit specializations.
A change to any of them can change the private state of all the others.

On `sema2/port-rest`, 2026-12-22: `declarations.h` is 1,435 lines,
included by 49 files outside its directory. Seven clause directories
refer to `DeclarationRules`. The last hundred lines of the header hold
the state of several unrelated operations.

This is how the first analysis grew `SemanticAnalysis`.

`PLAN-sema.md` puts rules in their clauses. `STYLE-sema.md` gives
each decision an owner and each operation its own state.
`PLAN-sema-migration.md` relies on the rule headers as the boundaries
between packages. M1, M3, M6 and M8 now share one.

## Design

A rule that needs only its arguments is a function. Related rules may
share a class holding `Context &`. An operation with state of its own
gets an object that lives as long as the operation, as
`OverloadResolution`, `ClassLayout` and `Substitution` do today.

The test is recursion. When analysing a nested class, which parts of
the outer class's analysis should the inner one inherit? Today the
answer is scattered among the fields of `DeclarationRules` and the
places that save and restore them. It should be apparent from the
arguments.

Keep genuine scope transitions in the context, with their guards.
Keep temporary state on the operation. Pass semantic results between
rules (`DeclSpecifiers`, `DeclaratorMeaning`, `TemplateHeads`).
Do not move the fields wholesale into `Context`, a common base or an
options structure.

Use existing owners first. Introduce a class when its first consumer
shows what it must own.

## D0 — Inventory

Use the libclang machinery of `src/scripts/sema-port.py` to list
each method, its callers and the fields it reads and writes. Group
by subclause. Identify the methods that need no instance state and
the cycles between groups.

For each field establish who sets it, which nested operations inherit
it and when it dies. Start with the uses of `Restore<T>`.

Record the suite results, include dependencies, `sizeof` the class
and the performance baseline below.

## D0 results

Measured at `4451f67f73` (`sema2/port-rest`), x86-64, clang 23.
`src/scripts/sema-port.py rules` prints the full table (each method's
group, fields read and written, callers, and each field's writers); run
it again rather than copying it here.  It sees a write as an assignment,
`++`, a container's `push`/`clear` or a `Restore` of the field; a write
through a non-const reference counts as a read.

### Methods

351 definitions.  NEEDS is what a method reaches through its calls: no
field at all, only `context`, or per-operation state.

| group | no field | context only | state |
|---|---|---|---|
| declaration | 10 | 93 | 62 |
| template | 2 | 32 | 72 |
| class | 6 | 32 | 35 |
| expression (lambdas) | | 1 | 4 |
| basic | | | 1 |
| exception | | | 1 |
| total | 18 | 158 | 175 |

`class`, `declaration` and `template` call each other: one cycle, so no
one of the three can be taken out alone.  D2-D4 move state first and keep
calls through `DeclarationRules` until D7.

### Fields

`context` and 21 per-operation fields.  "Nested class" is whether
`class_body` of a class inside the operation sees the outer value.

| field | set by | nested class | dies |
|---|---|---|---|
| `heads` | template declaration, abbreviated template | cleared | guard |
| `abbreviated_head`, `invented` | abbreviated template, parameter clause | inherited | guard; `invented` is assigned plainly |
| `instantiating` | explicit specialization and instantiation, templated declarations (cleared for variable templates) | inherited | guard |
| `specialization_heads` | `template <>` | reset for each member | guard |
| `specializing_member_template` | explicit specialization | inherited | guard |
| `member_head` | static data member definition | inherited | guard |
| `anonymous_body` | specified type | cleared | guard |
| `class_among` | specified type, class templates | consumed by `class_attributes` | guard |
| `deferred_initializers` | `class_body` | its own | the class's |
| `deferred_defaults`, `deferred_bodies`, `pending_exceptions` | `class_body` | the outermost class's | the outermost class's |
| `guide_access` | member specification | inherited | assigned plainly |
| `declarator_of` | members, friends, conversions; `Other` for nested declarators | inherited until a declaration sets it | guard |
| `constructor_declarator` | 12 places, some plain assignments | inherited | guard |
| `qualified_declarator` | 13 places | inherited | guard |
| `pack_declarator` | parameter declarator | inherited | guard |
| `static_member_declaration` | member declarator, member template | inherited | guard |
| `definition_at` | function definition | inherited | guard |
| `deduces_class` | specified type, converted type | inherited | guard |

So a nested class drops only `heads`, `anonymous_body` and its own
default member initializers.  Everything else it inherits.

This changes D3: a nested class does not get its own default arguments,
exception specifications or bodies.  They wait for the outermost class
([class.mem]/6, complete-class context).  Only the default member
initializers are per class today.

### Baseline

| | |
|---|---|
| `sizeof(DeclarationRules)` | 136 |
| `declarations.h` | 1,440 lines |
| C++ compiles that include it | 82 of 1,122 (53 files outside its directory name it) |
| rebuild after touching it, `-j 6`, CPUs 2-7, no ccache | 14.0 s wall, 72 s CPU |

The front end, `-std=c++20 -fsyntax-only`, on the 20 largest
programs of `test/cxx/run` that sema compiles (112,508 tokens, 4,194
declarations):

| | |
|---|---|
| instructions per token | 10,624 |
| instructions per declaration | 285,019 |
| heap allocations, all 20 | 140 |
| largest resident set | 19,936 kB |
| deepest stack (drd) | 192,903 bytes |

Region bytes are not reported for sema (`-fcxx-dump=stats` prints
nothing); the resident set stands in for them.

Suites: `layering`, `std-headers` and `sema-model` pass; `sema` 978
passed; `sema-programs` 3,376 passed (2,910 compile, 465 not yet, 1
rejected); `sema-run -O2` 2,910 passed.  Already failing before any
change, so compare by name: `sema-run -O0` 33 failures (symbol
differences), `sema-claims` 1 (one layout differs).

## D1 results

- 45 methods that one file alone calls are static functions of it,
  taking `Context &` where they used it.
- `DeclaratorMeaning`, `DeclSpecifiers` and `SimpleTypeKeywords` have
  their own headers (`declarator-meaning.h`, `decl-specifiers.h`,
  `simple-type-keywords.h`), which `declarations.h` includes.
- `declarations.h`: 1,440 lines to 1,187.  No field or lifetime changed
  (`sizeof(DeclarationRules)` not measured again).
- Suite outcomes as in D0, the two earlier failures included.

Left in the class:

- File-local methods that need another class's friendship
  (`ExpressionRules`) or a type nested in `DeclarationRules`: the
  structured binding rules, `subobject_initializer`, `new_deduced_type`
  and `specialized_member`.  Making them functions would widen access.
- The stateless methods other files call (the virtual-function and
  function-definition checks): they have no existing owner yet; D4 makes
  one for the former.

## D3 and D4 so far

- `DeferredMembers` (`rules/class/deferred-members.h`) owns what one class
  definition defers: default arguments, exception specifications, default
  member initializers and nested classes' bodies.  Four optional references
  of `DeclarationRules` became one, to the definition under way.
- `VirtualFunctionRules` (`rules/class/virtual-functions.h`) owns overriding.
  It has only `Context &`; `DeclarationRules` had six methods for it.
- `anonymous_body` is gone: what its one reader asked was decided by
  whether the class is nested.
- Objects and diagnostics of the 5,996 C++ tests are byte for byte as
  before, at `-O0` and `-O2`.

## The owners

A rule that needs only the context has an owner holding `Context &`:
`PlaceholderRules`, `StructuredBindingRules`, `StaticAssertRules`,
`CleanupRules`, `OperatorFunctionRules`, `UsingRules`, `EnumeratorRules`
(`rules/declaration/`), `AnonymousUnionRules`, `BaseClassRules`,
`BitFieldRules` (`rules/class/`).

An owner that calls the declaration rules holds `DeclarationRules &` (their
friend until D7):

| directory | owners |
|---|---|
| `declaration/` | `VariableRules`, `FunctionRules`, `FunctionDefinitionRules`, `EnumerationRules` |
| `class/` | `ClassRules`, `MemberRules`, `FriendRules`, `ConstructorInitializerRules`, `ConversionFunctionRules` |
| `template/` | `TemplateDeclarationRules`, `TemplateParameterRules`, `TemplateArgumentRules`, `SpecializationRules`, `VariableTemplateRules`, `ConstraintRules` |

- Each has a header of its name's topic.  `variables.cpp`, `functions.cpp` and
  `members.cpp` are new: `simple-declaration.cpp` went from 2,466 lines to
  under 600, `class-specifier.cpp` from 2,782 to under 1,400.
- `DeclarationRules` keeps the sequence of declarations, specifiers,
  declarators, parameters, namespaces and modules.
- Six fields are gone: `definition_at`, `class_among`,
  `imported_declaration`, `destruction_omitted` and `copies_elements` became
  arguments; `guide_access` was a copy of `Context::specified_access`.
- `UsingRules` and `AnonymousUnionRules` make a `DeclarationRules` of their
  own for a conversion-type-id and for a union's destructor: neither is part
  of the declaration around it, whose fields it must not inherit.
- Objects and diagnostics of 5,994 C++ tests are byte for byte as before, at
  `-O0` and `-O2`.
- The tree grew by 1,100 lines: 25 headers, their includes, and calls
  that name the owner.

## D5 results

- `DeclaratorPlace` (`declarator-meaning.h`) is what a declaration knows of
  its declarator before it is read: whose it is, whether its declarator-id
  is qualified, whether it may declare a pack, whether it is an immediate
  function's, and what takes a parameter's attributes.  It is an argument of
  `declarator`; six fields are gone, and the 31 guards that set them.
- A nested declarator starts from the defaults.  Nothing has to be reset for
  a parameter's, a trailing return type's or a conversion-type-id.
- `DeclaratorMeaning::place` keeps it for what is read after the declarator:
  the trailing requires-clause, and the checks of qualified declarations.
- One rule had depended on when a field was restored: a friend has no `this`
  in its trailing requires-clause.  It is written out now
  (`sema-friend-template-qualified`).
- One message changed: an attribute in a template argument of a parameter's
  type is refused as in any type; it had been taken for the parameter's.
- Objects and diagnostics of 5,994 C++ tests are byte for byte as before, at
  `-O0` and `-O2`.
- Front end, the 20 largest programs of `test/cxx/run` that compile: 1,448.9 M
  instructions before, 1,449.2 M after (+0.02 %).  Allocations, stack and the
  rebuild were not measured.

## D6 results

- `SpecifiersPlace` (`decl-specifiers.h`) is what a declaration knows of its
  specifiers before they are read; `deduces` is an argument of the functions
  that name a type.  `DeclaratorPlace` has the specifiers a function declarator
  is checked against.  Six fields are gone.
- Two messages changed: a placeholder in a template argument of a parameter or
  an alias is refused as in any type, and one in a template parameter's nested
  function type is refused, as clang does.

## D2 results

- `DeclarationPlace` (`declaration-place.h`) has the template-heads around a
  declaration, its `template <>`s and whether it specializes a member template.
  The owners in `template/`, `ClassRules`, `EnumerationRules`, `FriendRules` and
  `FunctionDefinitionRules` are given one and never change it: what is inside
  another head is an operation of its own.  Nine fields are gone, and the guards
  that set them; a class's members start from the defaults.
- `instantiating` was two questions: `DeclaratorPlace::template_id`, that the
  declarator-id may be a template-id, and
  `DeclarationPlace::explicit_instantiation`.
- The template parameter that the next `auto` invents is a local of its
  parameter-declaration-clause.
- A static data member's circumstances are `VariableRules::MemberPlace`.
- Found by its test (`sema-members-of-several-heads`) and fixed apart: an
  enumeration of a member template class could not be defined outside it.

## D7 results

- What waits for the outermost class is an argument, `deferred` in the three
  places.  While it moved, the field stayed and each reader compared the two:
  no test met a difference but the one below.
- A module that is not found is a fact of the `Context`.
- What other clauses had defined of `DeclarationRules` is theirs:
  `ModuleRules` (`module/modules.h`), `analyse_translation_unit`
  (`basic/translation-unit.h`), and file-local functions of the
  new-expression, the lambda-expression and the handler.
- The 17 friends are gone.  What others call is public; the steps are private.
- `vtest --check cxx-record-writers` reports a field beside the context, and a method defined
  outside `rules/declaration/`.  There is no exception to record.  Nine other
  pairs of a class and a directory have such methods (`CoroutineRules`,
  `UsingRules`, `Substitution`, `FriendRules`, `StatementRules`, ...); the check
  is for `DeclarationRules` alone.
- One behaviour changed: a default argument in a type inside a class
  (`using F = void(int = f());`, ill-formed) is analysed where it is written, as
  clang does.  It had waited for the class and was then dropped.
- The review of its pull request found two uses of a removed field that the
  5,994 tests do not have: the invented parameters of an abbreviated function
  template are of its own parameter clause (`AbbreviatedHead::clause`), not of a
  function type it returns; and a deduction guide's default argument waits for
  the class as a member function's does.

D2, D6 and D7 together, against D4:

- Objects and diagnostics of 5,994 C++ tests are byte for byte as before, at
  `-O0` and `-O2`.  4,680 of the tests, those of the lifetimes among them, are
  clean under ASan and UBSan.
- Front end, the 20 largest programs of `test/cxx/run` that compile: 4,871.9 M
  instructions before D5, 4,877.7 M after D7 (+0.12 %).  Page faults are the
  same.  Allocations and region bytes were not measured.
- Stack: 298 classes nested in each other fit in 1 MiB before D5, 275 after D7:
  the places are arguments of recursive functions.
- After touching `declarations.h`, 94 build steps: 19 s without ccache, `-j 6`
  (not measured before).

## D1 — Narrow the interface

Make local helpers local. Move shared result types to the headers
that describe them, so a consumer of `DeclaratorMeaning` need not
include all of `declarations.h`. Move stateless operations to their
existing owners. Remove unnecessary includes.

Keep the algorithms and state lifetimes unchanged.

## D2 — Templates (M6)

Move the methods defined in `rules/template/` to their template
owners. Start with argument interpretation and constraints, then
template declarations, explicit specialization and instantiation.

The operation owns its template-heads, specialization depth and
member-template status. Examine `instantiating` carefully: permission
to write a template-id in a declaration and the context being inside
an instantiation are different questions.

Test nested specializations, out-of-class member templates with several
template-heads, constrained redeclarations and failed substitution.

Done when `DeclarationRules` has no template-specific state.

## D3 — Class definitions (M3)

One class definition owns its deferred member initializers, default
arguments, exception specifications and function bodies. A nested
class gets its own collections. Preserve the order of completion and
the lifetime of the data across scratch frames.

Move anonymous class and union handling and the attributes belonging
to the class with it.

Test a nested class with pending work in both classes, an invalid
inner member and a later valid outer member.

Done when `DeclarationRules` has no references to deferred work.

## D4 — Class members (M3, M7, M8)

Move friends, overriding, abstractness, conversion functions and
constructor initializers to their class rules. Reuse
`SpecialMemberRules` for decisions it already makes.

The declarator determines what is declared. The member rules check
what that declaration requires.

Test hidden friends, friend templates, multiple inheritance,
deleted overrides and delegating constructors.

## D5 — Declarators (M1)

Give the analysis of one declarator its own operation. It takes the
specifiers and the circumstances of the declaration and returns
`DeclaratorMeaning`.

Account for `declarator_of`, `qualified_declarator`, `pack_declarator`
and `constructor_declarator`. Eliminate facts already known from the
syntax or the result.

Keep one recursive algorithm. Establish where a parameter declarator
starts an independent analysis.

Test nested function declarators, pointers to members, parameter packs,
qualified constructors, trailing return types and dependent exception
specifications.

Done when no caller sets a field before asking to read a declarator.

## D6 — Specifiers and definitions (M1, M3, M10)

Two changes, reviewed separately.

- A decl-specifier-seq produces `DeclSpecifiers`. Keep
  `SimpleTypeKeywords`, attributes and type-specific rules with their
  existing owners. Pass a class definition the attributes it needs.
- A function definition owns the work between matching its declaration
  and completing its body. Keep scopes with the context guards and
  statements and coroutines with their rules.

Test conflicting specifiers, attributed class definitions, deferred
member definitions and function-try-blocks.

## D7 — What remains

Read `simple-declaration.cpp` again. The common sequence should now
be visible: read the specifiers, interpret each declarator, find its
target scope, introduce or redeclare the entity, check it and analyse
its initializer. Preserve the point of declaration and the order in
which names become visible.

Keep that sequence in one place. Extract any remaining independent
decisions revealed by D0.

`DeclarationRules` should now hold only `Context &`. If the remaining
functions need no class, remove it.

Extend `vtest --check cxx-record-writers` to catch methods defined outside
their owning clause and the return of per-operation state to
`DeclarationRules`. Record the exceptions and why they exist.

## Verification

One mechanical move at a time. Review changes of lifetime separately.
Fix semantic defects in their own changes. No manifest updates to
accommodate a refactoring.

At each step build unity and file by file. Run `layering`, `cxx-record-writers`,
`std-headers`, `sema-model`, `sema`, `sema-programs`, `sema-claims`
and `sema-run` at `-O0` and `-O2`. Compare individual outcomes with
the parent revision, including refusals and diagnostic locations.
Equal totals can hide two changes.

For every lifetime change test nested entry, early failure and
successful analysis afterwards. Run those tests under ASan and UBSan.

At D0, D3, D5 and D7 measure instructions per declaration and per
token, allocations, region bytes, recursive stack use and the rebuild
after touching `declarations.h`. Same inputs and flags, `-j 6`.
Investigate regressions.

## During migration

The migration continues. New rules go to their intended owners from
D0 onward. A package that needs to extend an operation may extract
it first.

The measure of success is that adding a template or class rule
ordinarily leaves `declarations.h` untouched.

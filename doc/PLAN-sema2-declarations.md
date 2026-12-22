# PLAN-sema2-declarations: split DeclarationRules by ownership

Status: proposal.

## Problem

We split the files and kept the class.

`DeclarationRules` now covers declarations, class definitions, friends,
virtual functions, templates, constraints and explicit specializations.
A change to any of them can change the private state of all the others.

On `sema2/port-rest`, 2026-12-22: `declarations.h` is 1,435 lines,
included by 49 files outside its directory. Seven clause directories
refer to `DeclarationRules`. The last hundred lines of the header hold
the state of several unrelated operations.

This is how sema1 grew `SemanticAnalysis`.

`PLAN-sema2.md` puts rules in their clauses. `STYLE-sema.md` gives
each decision an owner and each operation its own state.
`PLAN-sema2-migration.md` relies on the rule headers as the boundaries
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

Use the libclang machinery of `src/scripts/sema2-port.py` to list
each method, its callers and the fields it reads and writes. Group
by subclause. Identify the methods that need no instance state and
the cycles between groups.

For each field establish who sets it, which nested operations inherit
it and when it dies. Start with the uses of `Restore<T>`.

Record the suite results, include dependencies, `sizeof` the class
and the performance baseline below.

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

Extend `vtest --check cxx-layering` to catch methods defined outside
their owning clause and the return of per-operation state to
`DeclarationRules`. Record the exceptions and why they exist.

## Verification

One mechanical move at a time. Review changes of lifetime separately.
Fix semantic defects in their own changes. No manifest updates to
accommodate a refactoring.

At each step build unity and file by file. Run `cxx-layering`,
`std-headers`, `sema2-model`, `sema2`, `sema2-programs`, `sema2-claims`
and `sema2-run` at `-O0` and `-O2`. Compare individual outcomes with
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

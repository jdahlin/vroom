# PLAN-sema2-migration: the old analysis's behaviour ported to sema2 in bulk

`PLAN-sema2.md` says what sema2 is and how it is built; this plan says how
the old analysis (`sema/`, `sema.h`, `emit/`, `vir-build/`, `abi/`:
"sema1" here) is worked through until nothing in it is missing from sema2.
The unit of work is a subsystem, read whole and ported whole, not one
refusal.  sema1 is the inventory of behaviour, the standard decides what is
correct, clang is the independent oracle, sema2's layers and
`STYLE-sema.md` are the target.  sema1 and the default stay in place
until "Switching" below is met.

## The inventory

`src/scripts/sema2-port.py` reads both analyses with libclang and keeps
`src/scripts/data/sema2-port.tsv`: a row per function of sema1 (a stable
ID from its file and signature, its lines and package) with a status:

- `ported`: its behaviour is in sema2, at the place named
- `partial`, `missing`: the note says what is left
- `replaced`: sema2 does it another way; the note says which
- `obsolete`: it served sema1's own structure; the note says what
- `out-of-scope`: an edition other than C++20, or a target sema2 lacks
- `unclassified`: nobody has read it

`update` takes in changed sources, `set` records a judgement, `report
[--since REV]` counts, `graph` gives calls and shared state, `candidates`
same-named functions (to look at: a name proves nothing).  A row is set by
someone who has read both sides and has a test that shows it.

Measured at the start (`c96e85c7ed`): 3,925 functions, 164,494 lines,
26,717 calls.  934 functions (96,899 lines, 20 of 22 packages) are one
cycle, and 507 of the 537 members of `SemanticAnalysis` in use are used by
more than one package: sema1 cannot be cut along its own calls.  sema2's
interfaces (`rules/*/*.h`) are the cut, so a package is ported against
those and may refuse (`not_yet`) at the edge of another.

## Verification

Both analyses run on the same input; nothing is compared by reading.

| suite | question | today |
|---|---|---|
| `vtest sema2` | clang's C++20 tests: the same error lines as clang | ratchet |
| `vtest sema2-programs` | which of `cxx/run`'s C++20 programs compile | ratchet |
| `vtest sema2-run -O L` | those, built, run, clang's symbols | all pass |
| `vtest sema2-claims` | types of declarations, resolved names and class layouts against sema1's, in partly refused files too | all agree |

Outcomes are kept apart: agree, refused (`not-yet`, with the subclause),
not parsed, rejected (clang compiles it: sema2 is wrong), crash, wrong
result.  A refusal may become an agreement and nothing else: when lifting
one uncovers a wrong rule, the rule is fixed or refuses.  A place where
sema1 is the one that is wrong goes in
`src/test/cxx/sema2/claims-intended.tsv` with the clause.

Not covered by a claim yet: the types and values of expressions (a sema2
expression has one token of place, not a range), and names of classes in
types.  Constants show through `static_assert`, conversions and value
categories through the overloads they select.

## Packages

In dependency order; packages on one line are independent of each other
apart from the central headers.

| | package | sema1 | sema2 files owned | needs |
|---|---|---|---|---|
| M1 | function types, attributes, enumerations, pointers to members | `declaration/` declarator-meaning, decl-specifier, attribute-specifier, enum*, parameter-declaration-clause, type-id; `expression/pointer-to-member-*`; `exception/noexcept-specifier.cpp` | `rules/declaration/*`, `lower/mangling.cpp` | |
| M2 | initialization | `declaration/` initializer, structured-binding, placeholder-type-specifier, default-argument | `rules/initialization/*`, `rules/declaration/placeholder-deduction.cpp`, `lower/` of aggregates | |
| M3 | classes | `class/*` | `rules/class/*`, `storage/` layout, `lower/` of vtables and special members | |
| M4 | constant evaluation | `expression/constant-*`, `folding.cpp` | `rules/expression/constant-expression.cpp`, `constant/` | `PLAN-sema2-constexpr.md` |
| M5 | new, delete, exceptions, lambdas | `expression/` new, delete, destructor-call, lambda-*, closure-type, throw; `exception/try-block.cpp`; `basic/allocation-functions.cpp` | new files | |
| M6 | templates and constraints | `template/*`, `instantiation.cpp` | `rules/template/*` | M1, #1522 |
| M7 | expressions, conversions, overloading, comparisons | `expression/*`, `overload/*`, `class/conversion-function.cpp`, `defaulted-comparison.cpp` | `rules/expression/*`, `rules/overload/*`, `rules/conversion/*` | M1 |
| M8 | names: using, unnamed and inline namespaces, linkage, friends | `basic/*`, `declaration/` using-declaration, namespace-definition, linkage-specification | `rules/basic/*` | |
| M9 | extensions, builtins, traits | `ext/*` | `rules/expression/builtin-call.cpp`, `type-traits.cpp` | M7 |
| M10 | statements, coroutines | `statement/*`, `coroutine-definition.cpp` | `rules/statement/*` | M5, M6 |
| M11 | lowering, ABI | `emit/*`, `vir-build/*`, `abi/*` | `lower/*` | each package lowers what it adds; what is left is swept here |

Risks: M3 and M4 touch `storage/` most; M6 is the largest and its order of
instantiation is where sema1's regressions are; M1's function type gains
fields that every compare, print and mangle must read.

### How a package is done

1. Read its sema1 files whole, and the tests that name them
   (`git log -S`, `src/test/cxx/run`, `src/test/cxx/sema`): each regression
   test there is a case the port must keep.
2. Settle what the central headers need (`model/`, `storage/storage.h`,
   `context/context.h`) first, as one small commit.
3. Translate whole algorithms onto sema2's views, handles and results.
   Cite the clause; what is left refuses with `not_yet`.
4. `vtest sema2 sema2-programs sema2-run sema2-claims sema2-model diag`,
   `--check spec-refs` (not part of `--check all`), and before a push the
   asan build, `g++-14 -fsyntax-only` and `cxx-run --msvc-root`; fix the
   differences in batches; `--bless` what was gained.
5. `sema2-port.py set` for each function read.  `vtest --check all`.

A package is finished when every row of its files has a status other than
`unclassified` and `missing`, no program in `programs.tsv` is refused for its
subclauses or rejected in its rules, and `sema2-run` passes at `-O0` and
`-O2`.

## Status

| date | rows judged (lines) | `cxx/run` compile | rejected, crash | `vtest sema2` agree | refusals |
|---|---|---|---|---|---|
| 2026-12-22, start (`c96e85c7ed`) | 0% | 300 of 3,204 | 116 | 108 of 978 | 9,493 |
| with #1522 | 0% | 390 of 3,228 | 126 | | |
| M10 on M4's base (443 of 3,231) | statements and coroutines all, 40% of the statements ported | 467 of 3,235 | 90 | 152 of 978 | 8,394 |
| with M2 | | 719 of 3,241 | 50 | 189 of 978 | 7,492 |
| with M1 | | 871 of 3,254 | 26 | 210 of 978 | 7,199 |
| with M3 | 11.5% | 1,214 of 3,269 | 18 | 231 of 978 | 6,868 |
| with M8, M9 | | 1,646 of 3,281 | 7 | 286 of 978 | 5,698 |
| M3, second round | | 1,796 of 3,292 | 7 | 303 of 978 | |
| with M5 | 14.5% | 2,002 of 3,310 | 7 | 382 of 978 | |
| with vector types | | 2,067 of 3,315 | 7 | 382 of 978 | |
| with classes, lambdas, templates and names (thread_local, attributes) | | 2,790 of 3,356 | 2 | 503 of 978 | 3,191 |

M10's coroutines came after M5 (`rules/declaration/coroutine-definition.cpp`):
the analysis only, as in the old one; lowering refuses a coroutine's code, and
a coroutine in a template refuses.  M10 left out: conditions and range iterators of class type that need conversion
functions or overloaded operators, structured bindings and implicit move
(M2), braced-init-list ranges, variable length arrays outside a local's own
type, `clang::musttail`, `clang::code_align`, register variables.

## Checkpoint

The rest of the port goes one package after another in one worktree
(branch `sema2/port-rest`, started at `8012183c62`, 2026-12-22), in this
order: verification, templates, names, expressions and conversions, constant
evaluation, builtins and extensions, declarations and initialization, classes
and overloads, statements with lambdas, exceptions, coroutines and recovery,
ABI and lowering, a sweep of the whole inventory.  sema1's source decides
what to implement, not the list of failing programs.  This section is kept
current; it is where work resumes.

- **Package**: templates, part 1 of 3 (declaring, specializing,
  instantiating); not finished: two refusals and the manifest.
- **Groups done**: verification.  Templates groups 1-3 (member declarations
  at class instantiation, members defined outside their templates, function
  and variable template declarations).  Then: static data member
  initializers and scoped member enumerations wait for their use; explicit
  specialization of members (member templates with their own head, a member
  enumeration, a conversion function, a constexpr member, in a non-template
  class) and the count of 'template<>'; explicit instantiation of member
  classes, constructors, destructors and conversion functions, and with
  attributes (visibility); the depth limit of variable templates; friends of
  class templates (dependent, qualified, constrained definitions); a member
  template's partial specializations for one specialization of its class
  template; `extern` with an explicit variable specialization; narrowing
  that a template argument decides.
- **Left in part 1** (each refuses):
  - `rules/class/class-specifier.cpp`: an explicit specialization written in
    a class template.  It needs the specialization kept with the template and
    looked for when the member template of a specialization is specialized
    (classes, functions and variables each).
  - `rules/template/explicit-specialization.cpp` `explicit_specialization`:
    a member variable template's specialization in its class (the
    member-declarator's parts have to reach
    `explicit_variable_specialization`); a partial specialization of a member
    variable template defined outside its class (`dcl.meaning`).
  - friends: `friend void A<T>::f();` with a head of its own
    (`dependent_member_friend`), a friend member of a dependent class, an
    access in a class template one of whose specializations is a friend
    (`rules/class/access.cpp`), a constrained friend template that is only
    declared, or that two declarations declare, a friend function two
    specializations define or declare differently.
  - `rules/initialization/`: an enumeration's and a constructor argument's
    value-dependent narrowing.
- **Next**: the two specialization refusals above, then the manifest: the
  large rows are unclassified (`sema2-port.py report --package templates`),
  first `explicit_specialization`, `instantiate_class`,
  `member_definition_of_template`, `function_template_definition` and
  `named_specialization`, none compared yet.  Then templates part 2.
- **Open dependencies**:
  - templates, part 3: `*this` in a template's member is not
    type-dependent, so `int x = *this;` with a dependent conversion
    function is rejected.
  - codegen: an explicit instantiation's constructors and destructors are
    not in clang's C5/D5 comdat groups.
  - declarations: a qualified enum-head-name is refused outside an explicit
    specialization; `operator new` with a dependent first parameter is
    accepted; a second declaration of an aligned typedef-name is refused
    (`typedef-aligned-class-name`, the one file `sema2-claims` still fails).
  - names: an `extern "C"` variable declared in two namespaces is two
    entities, [dcl.link]/7 says one (functions and a second definition
    likely too).
  - builtins: lowering refuses `__cpuid`/`__cpuidex` with two or three
    operands and `xgetbv`.
  - claims: most observations one side alone has are unexamined
    (`vtest sema2-claims --observations` lists them).
  - an error reported while a `Diagnostics::Trap` lives is swallowed and
    the program accepted: two were found and fixed, then every trap in
    sema2 was read (2026-12-22) and none is left; there is no check, so a
    new trap ends before its rule reports anything.
- **Results**: `vtest sema2` 516 agree, 0 wrong; 2,833 of 3,369 programs
  compile, 535 not yet, 1 rejected; `sema2-run -O2` all pass (also with
  VIR's verifiers), `-O0` 31 differ in symbols; `sema2-claims` 1 file
  differs, 22 lookup places partial; `diag` and `cxx-run` pass at -O0 and
  -O2; `--check all`, spec-refs, spec-anchors and g++-14 clean.
- **Baseline** (`8012183c62`): `vtest sema2` 503 agree, 0 wrong; 2,790 of
  3,356 programs compile, 2 rejected; `sema2-run -O2` all pass, `-O0` 30
  differ in symbols; `sema2-claims` 5 files differ; the manifest 16.2% of
  sema1's lines judged done, 94,130 unclassified.

## Intentional differences from clang

- A vector `a && a` or `a || a` is a mask, -1 in each true element, constant
  or not.  Clang folds an initializer of a `const` vector to 1 and computes
  -1 for the same expression at run time.

## Known silent differences

Each is to be implemented or refused; none may stay when sema2 becomes the
default.

- For the Microsoft ABI target sema2 names its symbols as Itanium does, so
  its objects only link with each other (the `sema2-*` programs of
  `cxx/run` run there for that reason).
- For the same target a class with virtual bases has the Itanium layout, not
  vbptr and vtordisp (sema1 too, TODO.md).

- A call that is a constant expression is folded where clang keeps it at `-O0`
  (`sema2-packed-bit-fields`): the function it calls is then not emitted.
  30 programs' symbols differ from clang's at `-O0`, most in the mangling
  of closures, member aliases and constraints; `vtest sema2-run -O 0`
  lists them.

One program is rejected: `address_of_temporary` takes the address of an
rvalue, an error clang lets a flag turn into a warning.

Refused for the Microsoft ABI target, where sema1 has them: pointers to
members (values, locals, calls) and classes with a destructor passed by
value.  The programs of `cxx/run` that need them say
`cxx-run-requires: os!=windows`; drop that when they are done.

What the back ends read from C's types and symbols, not from the VIR, is a
trap: sema2 gives them none.  Found so: variadic, the 32-bit result, arm64's
result registers.  `VTEST_QEMU=1 vtest sema2-run` runs the programs as arm64.

## Decisions repeated outside the rules

`STYLE-sema.md`, "Give each decision an owner": the evaluator and the
lowering consume what the analysis decided.  `cxx-layering` keeps both from
including `rules/`, but not from deciding again.  A search on 2026-12-22 (not
a line by line audit) found seven places; all are fixed:

| decision | made by | recorded in |
|---|---|---|
| a virtual destructor's deallocation function ([class.dtor]/16, /7) | `AllocationRules::destructor_deallocation` | `Class::deallocation`, `lacks_deallocation` |
| how a deallocation function is called ([expr.delete]/10, [expr.new]/28) | `usual_parameters`, now under `rules/` | `DeleteForm`, `NewForm` |
| a class's default constructor and its default arguments | `use_default_constructor` | `Class::default_construction` |
| a function of the x86 headers | its declaration | `Function::header_instruction` |
| which x86 operation, atomic or foldable builtin | the generated table | `BuiltinDescriptor` |
| `std`, `__fundamental_type_info` | their declarations | `Namespace::is_std`, `Class::is_fundamental_type_info` |

The first and third had accepted ill-formed programs: a deleted, ambiguous,
inaccessible or unsuitable `operator delete` of a class with a virtual
destructor, and a subobject with several default constructors.  Beside them,
[class.virtual]/17 (deleted and non-deleted overriders) was not checked.

## Switching

sema2 becomes the default when: every row is judged and none in scope is
`missing` or `partial` without an accepted reason; `vtest cxx-run` and
`cxx-sema` give at least sema1's results with `-fsema2`; the packages of
`packages/` build and run; compile time and peak memory are at most
sema1's on Stockfish and OpenTTD; and C++11 to C++26 are either in sema2 or
kept on sema1 by a decision.  Then sema1 is removed.

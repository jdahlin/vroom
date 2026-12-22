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

M10's coroutines came after M5 (`rules/declaration/coroutine-definition.cpp`):
the analysis only, as in the old one; lowering refuses a coroutine's code, and
a coroutine in a template refuses.  M10 left out: conditions and range iterators of class type that need conversion
functions or overloaded operators, structured bindings and implicit move
(M2), braced-init-list ranges, variable length arrays outside a local's own
type, `clang::musttail`, `clang::code_align`, register variables.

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

- About 140 attributes are accepted as hints (`rules/declaration/attributes.cpp`)
  though some change the program or must be diagnosed: `noinline`, `optnone`,
  `returns_twice`, `error`, `disable_tail_calls`, `tls_model`, ...

What the back ends read from C's types and symbols, not from the VIR, is a
trap: sema2 gives them none.  Found so: variadic, the 32-bit result, arm64's
result registers.  `VTEST_QEMU=1 vtest sema2-run` runs the programs as arm64.

## Decisions repeated outside the rules

`STYLE-sema.md`, "Give each decision an owner": the evaluator and the
lowering consume what the analysis decided.  `cxx-layering` keeps both from
including `rules/`, but not from deciding again.  Found by reading
(2026-12-22), to be moved into the rules and the model:

| where | what it decides again | seen effect |
|---|---|---|
| `lower/new-delete.cpp` `free_object` | the deallocation function of a virtual destructor ([class.dtor]/16): lookup and selection | a deleted or ambiguous `operator delete` is accepted; clang rejects both |
| `lower/lowering.cpp` and `context/evaluation/class-object.cpp` `default_initialize` | which default constructor runs; only the lowering reads the recorded `default_construction()` | none found; `D` with an ambiguous `M()` is refused as [expr.const] where clang says the constructor is deleted |
| `lower/new-delete.cpp` | whether the chosen deallocation function is a usual one | none found |
| `lower/builtins.cpp` `header_instruction` | an x86 header's function by its spelling | none found |
| `context/evaluation/builtin.cpp`, default case | a foldable builtin by its spelling | none found |
| `lower/x86-builtins.cpp` | which x86 builtin, by comparing spellings of the descriptor | none found |
| `lower/mangling.cpp` `is_std`, `lower/lowering.cpp` `__fundamental_type_info` | an entity by its name | none found |

## Switching

sema2 becomes the default when: every row is judged and none in scope is
`missing` or `partial` without an accepted reason; `vtest cxx-run` and
`cxx-sema` give at least sema1's results with `-fsema2`; the packages of
`packages/` build and run; compile time and peak memory are at most
sema1's on Stockfish and OpenTTD; and C++11 to C++26 are either in sema2 or
kept on sema1 by a decision.  Then sema1 is removed.

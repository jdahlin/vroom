# Plan: the walker as a template over its target

Status: design decided 2026-11-29 (a template, not two namespaces); T0 done:
one file converted.  Needed before codegen and `arch` can move into
namespaces (PLAN-cxx-style C5): today the walker is compiled twice under
names built by `#define`, which a namespace cannot follow.

## Today

- `codegen/walk/` (about 8,900 lines) is compiled twice into the codegen
  unity TU: as x86-64's lowering walker, and again from
  `codegen/vir/walker-instance.cpp` with `WALK_PREFIX=virbuild_`.
- `walk/prefix.h` (generated) renames 142 walker functions per instance;
  `WALK_LOWER(name)` pastes the target's prefix on 83 lowering operations
  (771 call sites).
- 12 `#ifdef WALK_PREFIX` blocks are where the two differ.

## Design

A target is a type.  A walker function is a template over it:

    template <class Target>
    static codegen_value walker_divide_signed_power_of_two(codegen_context *e, ...);

and calls `Target::bin(...)` where it called `WALK_LOWER(bin)(...)`: the
operations keep their names.
`walk/target.h` defines the target of each instantiation, today as constexpr
pointers to the existing functions, so nothing changes in what is called.

The walker's functions call each other, and a template does not pick up the
per-instance names, so while files move one at a time the target also
carries the walker functions not yet converted.  When all are templates
those entries go, and so do `prefix.h`, `unprefix.h`, `WALK_LOWER` and
`gen-walkprefix.py`; the second instantiation is `walker<VirTarget>`.

## Steps

| Step | | Status |
|---|---|---|
| T0 | `walk/target.h`; `division-signed-power-of-two` as a template | done: outputs identical in all 13 `vcc-same.py` modes, same binary size, vcc suite passes |
| T1 | the other two division files and `switch-values` | done: outputs identical, `vpp` 4 KB larger, vcc suite at -O1 and -O2 |
| T2 | the 88 functions closed under calls (below) | analysed; needs a conversion tool |
| T3 | `statement.cpp` | |
| T4 | `expression.cpp` (5,400 lines; split by topic first) | |
| T5 | the `#ifdef WALK_PREFIX` blocks to `if constexpr` | |
| T6 | remove the prefix machinery; the VIR files' `#define WALK_PREFIX` | |
| T7 | `namespace codegen` (PLAN-cxx-style C5) | |

Each step: `vcc-same.py` against the step before must be identical, and the
instruction gate (`vbench.py gate`) within budget, since the walker is on the
compile path.

T0 and T1 against main: vpp's user instructions compiling 400 test files
change by -0.04 % at -O0, -0.02 % at -O1 and +0.01 % at -O2.

## T2, as measured (2026-11-29)

Call graph of `statement.cpp` and `expression.cpp` (134 functions parsed of
139): 88 functions (about 2,250 lines, 41 with lowering operations, 22
using the walker state) call only each other, so they can move together;
the other 46 (about 5,100 lines) call them and one another.

What a conversion tool has to do, which T1's script did not need to:
- put the templates in guarded headers (the `.cpp` files are still compiled
  twice), with forward declarations for the recursion among them;
- move the file-local types and tables a template uses out of the `.cpp`;
- turn calls within the set into `walker_f<Target>(...)`, and keep a
  `walk_f` wrapper only where unconverted code or a lowering calls it.

## To settle in T1

- (T1: kept as function pointers, which compiled everywhere it was used.)
- Whether the target's entries stay function pointers or become static
  member functions the lowerings define (clearer errors, no pointer to
  inline through).
- Where the templates live: headers named after today's files, as in T0, or
  one `walker.h` per topic.

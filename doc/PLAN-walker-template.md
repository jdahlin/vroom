# Plan: the walker as a template over its target

Status: design decided 2026-11-29 (a template, not two namespaces); T0-T6
done: the walker is compiled once and every function is a template over its
target.  T7 (`namespace codegen`) is left.  After main moves, rerun
`walker-template.py` (on the unconverted big files) and `walker-single.py`.

## Before (2026-11-29)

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
| T2-T4 | `statement.cpp` and `expression.cpp`: all 133 functions, 80 lowering operations, by `src/tools/walker-template.py` | done: outputs identical in all 13 modes; vcc suite at -O1..-O3; cxx-run; instructions within 0.07 %; `vpp` 10 KB larger |
| T5 | the `#ifdef WALK_PREFIX` blocks to `if constexpr` | done (`src/tools/walker-single.py`) |
| T6 | compile the walker once; remove the prefix machinery | done: identical in all 13 modes, suites at -O1..-O3 (also with VIR's verifier), instructions within 0.03 %, `vpp` 10 KB larger |
| T7 | `namespace codegen` (PLAN-cxx-style C5) | |

Each step: `vcc-same.py` against the step before must be identical, and the
instruction gate (`vbench.py gate`) within budget, since the walker is on the
compile path.

T0 and T1 against main: vpp's user instructions compiling 400 test files
change by -0.04 % at -O0, -0.02 % at -O1 and +0.01 % at -O2.

## How the big files were converted (T2-T4)

No code moved to headers: while the `.cpp` files are compiled twice, each
function is a template where it is (`walk_f_t`, renamed per instantiation
by `prefix.h` like any walker function), so file-local types and tables
stay put.  `walk/templates.h` declares them all for the recursion; a
template another walker file calls has external linkage and an explicit
instantiation (the file-by-file build); what code outside the walker calls
stays as a `walk_f` wrapper.  The target's entries are `op_NAME` (`asm`
and `alloca` are a keyword and a macro).  `walker-template.py` makes the
conversion from the unconverted files, so after main moves it is rerun,
not merged.

The migration of `PLAN-cxx-style.md` edits the walker too: its patch 02 was
regenerated for this tree, and `namespace codegen` can be tried again (T7).

# Trial: arm64 on the shared walker

Status: trial done 2026-11-29, on top of PLAN-walker-template.md.  Off by
default (`-fa64-walker`, below `-O2` only).  Whether to continue is open.

## What it is

A third walker target, `a64_walk_target`, with its operations in
`src/arch/a64/codegen/walker-lowering.cpp` (650 lines): integer and pointer
scalars, frame and symbol memory, branches, direct and indirect calls.
The other 43 operations give the function up, and the direct generator
compiles it as before.  `-fvir-report` prints one line per function with
the reason.  `-g` and `-O2` and up never use it.

## Results

Test programs: `test/vcc`, `test/gcc-torture`, `test/tcc-tests2`.

| | |
|---|---|
| functions the walker compiled (`-O1 -fno-vir`) | 16,220 of 19,715 (82 %) |
| C suites with the flag, `-O0` and `-O1` | 2220 of 2220 pass |
| `vcc-abi.py`, the flag on vcc's side | 41 pass, 0 fail |
| output without the flag (`vcc-same.py`, 13 modes) | identical to main |
| `vpp` size | +186 KB (+1.7 %), a third instantiation of the walker |

Code quality, assembly of the functions both compiled:

| | instructions | loads and stores |
|---|---|---|
| `-O0` | +34 % | +9 % |
| `-O1` | +30 % | +35 % |

Most common reasons to give up: a type that is not an integer scalar
(991), tail calls (558), conversions (292), vectors (491), floating point,
record results and stack arguments (180), inline asm (154).

## Why the code is longer (measured 2026-11-29, `-O1 -fno-vir`)

Two corpora: the test programs, and SQLite's amalgamation (3.50.4, 1417 of
1924 functions through the walker).  The test programs are dominated by
generated code; SQLite is the better guide, and there the gap is far larger.

Each cause was tried with temporary code in the new target (not committed).
Instructions compared with the direct generator:

| walker with | test programs | SQLite |
|---|---|---|
| as committed | +30 % | +78 % |
| immediate operands (add, sub, shifts, multiply by a power of two) | +12 % | +73 % |
| six register locals | +27 % | +58 % |
| both | +9 % | +52 % |

With both, the C suites pass 2220 of 2220 at `-O1`.  Register locals made 64
fewer SQLite functions go through the walker (not looked into), so rows
cover slightly different functions; each compares the same ones on both
sides.

- What is left in SQLite is mostly frame traffic: loads from the frame are
  +26 % of the direct generator's total and stores +22 %.
- Part of it is the walker's argument staging: arguments go to frame slots
  and are loaded back into x0-x7 (7.7 % of the walker's instructions).
- Part is a value reloaded in the instruction after its store (5.0 %): the
  new target records no frame slot tags, so `opt.cpp` does not forward.
  The two counts may overlap.
- The rest is not attributed: locals beyond the six, and the walker's own
  temporaries.
- Logical immediates (`and`, `orr`, `eor`) miscompiled 39 tests when emitted
  from the walker's operations; the cause is not known, and the figures with
  immediates leave them out.

## What it says

- Getting correct code is cheap: the walker's C semantics carried over with
  no arm64 changes outside the new file.
- Immediates and register locals are cheap too, and close most of the gap on
  the test programs, but not on real code.
- Closing it there needs frame slot tags for `opt.cpp`, and arguments
  computed straight into their registers, which is a change to the walker's
  call sequence and so touches x86-64 too.
- Floating point, vectors, records, varargs, inline asm, tail calls and the
  Apple ABI are all still to do.

## Not checked

Darwin targets, `-g`, exceptions, the file-by-file build (`make
VCC_UNITY=`), compile speed, a kernel build.

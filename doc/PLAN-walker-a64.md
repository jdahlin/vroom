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

## What it says

- Getting correct code is cheap: the walker's C semantics carried over with
  no arm64 changes outside the new file.
- The code is worse, and the cause is not measured in detail.  Known gaps:
  no register variables (the walker's `local` returns false), only the ten
  callee-saved temporaries, no immediate operands, no frame slot tags (so
  `opt.cpp` leaves stack slots alone), no select, multiply-add or constant
  division recipes in the new operations.
- The direct generator's `-O1` quality would have to be rebuilt as walker
  hooks before it could be replaced, and floating point, vectors, records,
  varargs, inline asm and the Apple ABI are all still to do.

## Not checked

Darwin targets, `-g`, exceptions, the file-by-file build (`make
VCC_UNITY=`), compile speed, a kernel build.
